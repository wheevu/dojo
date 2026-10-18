// main.cpp - the judge CLI.
//
//   judge run <problem-dir> <solution-file> [--timeout <seconds>] [--direct]
//   judge --selftest
//
// stdout carries verdict JSON and nothing else; every human line goes to stderr.
// Exit codes: 0 when a run completed (pass or fail), 2 on usage or input errors,
// 1 when the selftest finds a fixture that does not match its expectation.

#include "runner.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

namespace fs = std::filesystem;
using judge::Diag;
using judge::RunOptions;
using judge::Verdict;

namespace {

constexpr long long kSelftestTimeoutMs = 2000;  // the shipped default stays 5 s; the timeout fixtures do not need it

const char* kUsage =
    "judge - compile a solution with sanitizers and with -O2, run it against a problem's tests, emit a verdict\n"
    "\n"
    "usage:\n"
    "  judge run <problem-dir> <solution-file> [--timeout <seconds>] [--direct]\n"
    "  judge --selftest\n"
    "  judge --help\n"
    "\n"
    "  run         build the solution twice (address+undefined sanitizers at -O1, then -O2), run every\n"
    "              tests/NNN.in, compare stdout with tests/NNN.out, and print verdict JSON to stdout\n"
    "  --timeout   per-test wall timeout in seconds, fractions allowed (default 5)\n"
    "  --direct    compile the solution as a full program even when the problem dir has a harness\n"
    "  --selftest  run the shipped fixtures and check their expected outcomes; a summary JSON goes to stdout\n"
    "\n"
    "problem dir contract: problem.md, tests/NNN.in + tests/NNN.out, optional interface.h + harness.cpp\n"
    "exit codes: 0 run completed, 1 selftest mismatch, 2 usage or input error\n";

void note(const std::string& line) {
    std::fputs(line.c_str(), stderr);
    std::fputc('\n', stderr);
}

std::string executablePath(const char* argv0) {
    std::error_code ec;
    if (argv0 != nullptr && std::strchr(argv0, '/') != nullptr) {
        return fs::path(argv0).string();
    }
#ifdef __APPLE__
    uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    if (size > 1) {
        std::string buffer(size, '\0');
        if (_NSGetExecutablePath(buffer.data(), &size) == 0) {
            buffer.resize(std::strlen(buffer.c_str()));
            const fs::path resolved = fs::weakly_canonical(buffer, ec);
            return ec ? buffer : resolved.string();
        }
    }
#endif
    return argv0 != nullptr ? std::string(argv0) : std::string("judge");
}

bool looksLikeJson(const std::string& text) {
    size_t at = 0;
    while (at < text.size() && std::isspace(static_cast<unsigned char>(text[at])) != 0) {
        ++at;
    }
    if (at >= text.size() || text[at] != '{') {
        return false;
    }
    int braces = 0;
    int brackets = 0;
    bool inString = false;
    bool escaped = false;
    for (; at < text.size(); ++at) {
        const char c = text[at];
        if (inString) {
            if (escaped) {
                escaped = false;
            } else if (c == '\\') {
                escaped = true;
            } else if (c == '"') {
                inString = false;
            } else if (static_cast<unsigned char>(c) < 0x20) {
                return false;
            }
            continue;
        }
        if (c == '"') {
            inString = true;
        } else if (c == '{') {
            ++braces;
        } else if (c == '}') {
            if (--braces < 0) {
                return false;
            }
        } else if (c == '[') {
            ++brackets;
        } else if (c == ']') {
            if (--brackets < 0) {
                return false;
            }
        }
    }
    return !inString && braces == 0 && brackets == 0;
}

std::string trimmed(const std::string& value) {
    size_t begin = 0;
    size_t end = value.size();
    while (begin < end && (std::isspace(static_cast<unsigned char>(value[begin])) != 0)) {
        ++begin;
    }
    while (end > begin && (std::isspace(static_cast<unsigned char>(value[end - 1])) != 0)) {
        --end;
    }
    return value.substr(begin, end - begin);
}

std::vector<std::string> splitTabs(const std::string& line) {
    std::vector<std::string> cells;
    std::string current;
    for (const char c : line) {
        if (c == '\t') {
            cells.push_back(trimmed(current));
            current.clear();
        } else {
            current.push_back(c);
        }
    }
    cells.push_back(trimmed(current));
    return cells;
}

int countTests(const fs::path& problemDir) {
    std::error_code ec;
    int count = 0;
    for (const fs::directory_entry& entry : fs::directory_iterator(problemDir / "tests", ec)) {
        if (ec) {
            break;
        }
        if (entry.is_regular_file() && entry.path().extension() == ".in") {
            ++count;
        }
    }
    return count;
}

int countOccurrences(const std::string& haystack, const std::string& needle) {
    if (needle.empty()) {
        return 0;
    }
    int count = 0;
    for (size_t at = haystack.find(needle); at != std::string::npos; at = haystack.find(needle, at + needle.size())) {
        ++count;
    }
    return count;
}

struct Fixture {
    std::string solution;  // path relative to the problem dir
    std::string expect;    // pass | fail | timeout | sanitizer | compile-error
    std::string mode;      // harness (default) | direct
};

bool readFixtures(const fs::path& file, std::vector<Fixture>& fixtures, std::string& error) {
    std::ifstream stream(file);
    if (!stream) {
        error = "cannot read " + file.string();
        return false;
    }
    std::string line;
    while (std::getline(stream, line)) {
        const std::string clean = trimmed(line);
        if (clean.empty() || clean[0] == '#') {
            continue;
        }
        const std::vector<std::string> cells = splitTabs(line);
        if (cells.size() < 2) {
            error = file.string() + ": expected <solution>\\t<expectation>[\\tmode], got: " + clean;
            return false;
        }
        Fixture fixture;
        fixture.solution = cells[0];
        fixture.expect = cells[1];
        fixture.mode = cells.size() > 2 ? cells[2] : "harness";
        if (fixture.expect != "pass" && fixture.expect != "fail" && fixture.expect != "timeout" &&
            fixture.expect != "sanitizer" && fixture.expect != "compile-error") {
            error = file.string() + ": unknown expectation \"" + fixture.expect + "\"";
            return false;
        }
        if (fixture.mode != "harness" && fixture.mode != "direct") {
            error = file.string() + ": unknown mode \"" + fixture.mode + "\"";
            return false;
        }
        fixtures.push_back(fixture);
    }
    return true;
}

std::string actualOutcome(const Verdict& verdict) {
    if (!verdict.compiled) {
        return "compile-error";
    }
    if (!verdict.sanitizerDiagnostic.empty()) {
        return "sanitizer";
    }
    if (verdict.timedOut > 0) {
        return "timeout";
    }
    if (verdict.failed > 0) {
        return "fail";
    }
    return "pass";
}

// Empty string means the run matches the fixture's expectation.
std::string checkExpectation(const Fixture& fixture, const Verdict& verdict, const std::string& diagnostics, int testCount) {
    if (!verdict.compiled) {
        if (fixture.expect == "compile-error") {
            return verdict.compileError.empty() ? "compiled=false but compileError is empty" : std::string();
        }
        return "the solution did not compile: " + verdict.compileError;
    }
    if (static_cast<int>(verdict.results.size()) != testCount) {
        return "ran " + std::to_string(verdict.results.size()) + " test(s), expected " + std::to_string(testCount);
    }

    if (fixture.expect == "pass") {
        if (verdict.passed != testCount) {
            return std::to_string(verdict.passed) + "/" + std::to_string(testCount) + " tests passed";
        }
        if (!verdict.sanitizerDiagnostic.empty()) {
            return "a sanitizer reported: " + verdict.sanitizerDiagnostic;
        }
        if (diagnostics.find("mismatch at line") != std::string::npos) {
            return "diagnostics mention a mismatch";
        }
        return {};
    }
    if (fixture.expect == "fail") {
        if (verdict.failed < 1) {
            return "expected at least one failing test, got none";
        }
        if (verdict.timedOut > 0) {
            return "expected a mismatch, the run timed out instead";
        }
        if (diagnostics.find("mismatch at line") == std::string::npos) {
            return "the first mismatching line pair was not shown on stderr";
        }
        return {};
    }
    if (fixture.expect == "timeout") {
        if (verdict.timedOut < 1) {
            return "expected a timeout, got none";
        }
        const int drained = countOccurrences(diagnostics, "process group empty: yes");
        if (drained != verdict.timedOut) {
            return std::to_string(drained) + " of " + std::to_string(verdict.timedOut) +
                   " timed-out test(s) confirmed an empty process group (no orphan proof)";
        }
        return {};
    }
    if (fixture.expect == "sanitizer") {
        if (verdict.sanitizerDiagnostic.empty()) {
            return "no sanitizer diagnostic was captured";
        }
        const std::string& report = verdict.sanitizerDiagnostic;
        if (report.find("Sanitizer") == std::string::npos && report.find("runtime error:") == std::string::npos) {
            return "the captured diagnostic does not look like a sanitizer report: " + report;
        }
        if (verdict.failed < 1) {
            return "a sanitizer reported but no test is marked failed";
        }
        return {};
    }
    return "unknown expectation " + fixture.expect;
}

fs::path resolveFixtureRoot(const std::string& exe) {
    std::error_code ec;
    const fs::path compiled(JUDGE_FIXTURE_DIR);
    if (fs::is_directory(compiled, ec)) {
        return compiled;
    }
    const fs::path sibling = fs::path(exe).parent_path() / ".." / "problems";
    if (fs::is_directory(sibling, ec)) {
        return fs::weakly_canonical(sibling, ec);
    }
    const fs::path local("problems");
    if (fs::is_directory(local, ec)) {
        return fs::absolute(local, ec);
    }
    return compiled;
}

// One end-to-end pass through the real CLI: stdout must be JSON only, and the
// build/run progress must land on stderr.
std::string checkCliEndToEnd(const std::string& exe, const fs::path& problemDir, const fs::path& solution) {
    const Diag silent = [](const std::string&) {};
    const judge::ChildResult child = judge::runChild({exe, "run", problemDir.string(), solution.string()}, {}, 120000, silent);
    if (!child.spawned) {
        return "cannot re-exec " + exe + ": " + child.error;
    }
    if (child.timedOut) {
        return "re-exec of " + exe + " timed out";
    }
    if (child.exitCode != 0) {
        return "re-exec exited " + std::to_string(child.exitCode) + ": " + child.err;
    }
    if (!looksLikeJson(child.out)) {
        return "stdout is not a JSON object: " + child.out.substr(0, 200);
    }
    if (child.out.find("\"summary\"") == std::string::npos || child.out.find("\"compiled\": true") == std::string::npos) {
        return "verdict JSON is missing summary or compiled: " + child.out.substr(0, 200);
    }
    if (child.out.find("judge:") != std::string::npos) {
        return "human diagnostics leaked to stdout: " + child.out.substr(0, 200);
    }
    if (child.err.find("judge: compile:") == std::string::npos || child.err.find("judge: test ") == std::string::npos) {
        return "stderr does not carry the build and test diagnostics";
    }
    return {};
}

int runSelftest(const std::string& exe) {
    const fs::path fixtureRoot = resolveFixtureRoot(exe);
    note("selftest: fixtures from " + fixtureRoot.string());
    std::error_code ec;
    if (!fs::is_directory(fixtureRoot, ec)) {
        note("selftest: no fixture directory at " + fixtureRoot.string());
        return 1;
    }

    std::vector<fs::path> problems;
    for (const fs::directory_entry& entry : fs::directory_iterator(fixtureRoot, ec)) {
        if (entry.is_directory() && fs::is_regular_file(entry.path() / "selftest.tsv", ec)) {
            problems.push_back(entry.path());
        }
    }
    std::sort(problems.begin(), problems.end());
    if (problems.empty()) {
        note("selftest: no problem dir with a selftest.tsv under " + fixtureRoot.string());
        return 1;
    }

    int total = 0;
    int passed = 0;
    std::vector<std::string> failures;

    for (const fs::path& problemDir : problems) {
        std::vector<Fixture> fixtures;
        std::string error;
        if (!readFixtures(problemDir / "selftest.tsv", fixtures, error)) {
            note("selftest: " + error);
            ++total;
            failures.push_back(problemDir.filename().string() + " (bad selftest.tsv)");
            continue;
        }
        const int testCount = countTests(problemDir);
        const std::string problemName = problemDir.filename().string();

        for (const Fixture& fixture : fixtures) {
            const fs::path solution = problemDir / fixture.solution;
            const std::string label = problemName + "/" + fixture.solution;

            std::string diagnostics;
            const Diag tee = [&diagnostics](const std::string& line) {
                diagnostics += line;
                diagnostics += '\n';
                note(line);
            };

            RunOptions options;
            options.timeoutMs = kSelftestTimeoutMs;
            options.forceDirect = fixture.mode == "direct";

            Verdict verdict;
            std::string runError;
            ++total;
            note("selftest: " + label + " expect=" + fixture.expect + " mode=" + fixture.mode);
            if (!judge::runProblem(problemDir.string(), solution.string(), options, tee, verdict, runError)) {
                note("selftest: " + label + " FAIL - " + runError);
                failures.push_back(label + " (" + runError + ")");
                continue;
            }

            const std::string actual = actualOutcome(verdict);
            const std::string reason = checkExpectation(fixture, verdict, diagnostics, testCount);
            const std::string summary = std::to_string(verdict.passed) + " passed, " + std::to_string(verdict.failed) +
                                        " failed, " + std::to_string(verdict.timedOut) + " timed out, " +
                                        std::to_string(verdict.totalMs) + " ms";
            if (reason.empty()) {
                ++passed;
                note("selftest: " + label + " expect=" + fixture.expect + " actual=" + actual + " -> ok (" + summary + ")");
            } else {
                note("selftest: " + label + " expect=" + fixture.expect + " actual=" + actual + " -> FAIL: " + reason +
                     " (" + summary + ")");
                failures.push_back(label + ": " + reason);
            }
        }
    }

    // Prove the CLI contract on one real pass fixture.
    bool cliChecked = false;
    for (const fs::path& problemDir : problems) {
        std::vector<Fixture> fixtures;
        std::string error;
        if (!readFixtures(problemDir / "selftest.tsv", fixtures, error)) {
            continue;
        }
        for (const Fixture& fixture : fixtures) {
            if (fixture.expect != "pass") {
                continue;
            }
            const std::string label = problemDir.filename().string() + "/" + fixture.solution;
            const std::string reason = checkCliEndToEnd(exe, problemDir, problemDir / fixture.solution);
            ++total;
            cliChecked = true;
            if (reason.empty()) {
                ++passed;
                note("selftest: cli check (judge run " + label + ") -> ok (exit 0, stdout JSON only, diagnostics on stderr)");
            } else {
                note("selftest: cli check (judge run " + label + ") -> FAIL: " + reason);
                failures.push_back("cli check: " + reason);
            }
            break;
        }
        if (cliChecked) {
            break;
        }
    }
    if (!cliChecked) {
        note("selftest: no pass fixture was available for the cli check");
    }

    if (failures.empty()) {
        note("selftest: " + std::to_string(passed) + "/" + std::to_string(total) + " checks matched");
    } else {
        note("selftest: " + std::to_string(passed) + "/" + std::to_string(total) + " checks matched; failures:");
        for (const std::string& failure : failures) {
            note("  - " + failure);
        }
    }

    std::ostringstream json;
    json << "{\"selftest\": {\"checks\": " << total << ", \"passed\": " << passed << ", \"failed\": "
         << (total - passed) << "}}\n";
    std::fputs(json.str().c_str(), stdout);

    return failures.empty() ? 0 : 1;
}

bool parseSeconds(const std::string& text, long long& ms) {
    try {
        const double seconds = std::stod(text);
        if (!(seconds > 0.0) || seconds > 3600.0) {
            return false;
        }
        ms = static_cast<long long>(seconds * 1000.0 + 0.5);
        if (ms < 1) {
            ms = 1;
        }
        return true;
    } catch (...) {
        return false;
    }
}

}  // namespace

int main(int argc, char** argv) {
    const std::string exe = executablePath(argc > 0 ? argv[0] : nullptr);

    if (argc >= 2 && (std::strcmp(argv[1], "--help") == 0 || std::strcmp(argv[1], "-h") == 0)) {
        std::fputs(kUsage, stderr);
        return 0;
    }
    if (argc >= 2 && std::strcmp(argv[1], "--selftest") == 0) {
        return runSelftest(exe);
    }
    if (argc < 2 || std::strcmp(argv[1], "run") != 0) {
        std::fputs(kUsage, stderr);
        return 2;
    }

    std::string problemDir;
    std::string solutionFile;
    RunOptions options;
    for (int i = 2; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--timeout") {
            if (i + 1 >= argc || !parseSeconds(argv[i + 1], options.timeoutMs)) {
                note("judge: --timeout needs a positive number of seconds (default 5)");
                return 2;
            }
            ++i;
        } else if (arg == "--direct") {
            options.forceDirect = true;
        } else if (arg == "--keep") {
            options.keepWorkDir = true;
        } else if (!arg.empty() && arg[0] == '-') {
            note("judge: unknown option " + arg);
            std::fputs(kUsage, stderr);
            return 2;
        } else if (problemDir.empty()) {
            problemDir = arg;
        } else if (solutionFile.empty()) {
            solutionFile = arg;
        } else {
            note("judge: unexpected extra argument " + arg);
            std::fputs(kUsage, stderr);
            return 2;
        }
    }
    if (problemDir.empty() || solutionFile.empty()) {
        std::fputs(kUsage, stderr);
        return 2;
    }
    if (std::getenv("JUDGE_KEEP") != nullptr) {
        options.keepWorkDir = true;
    }

    const Diag toStderr = [](const std::string& line) { note(line); };
    Verdict verdict;
    std::string error;
    if (!judge::runProblem(problemDir, solutionFile, options, toStderr, verdict, error)) {
        note("judge: " + error);
        std::fputs(kUsage, stderr);
        return 2;
    }
    const std::string json = judge::verdictToJson(verdict);
    std::fputs(json.c_str(), stdout);
    return 0;
}
