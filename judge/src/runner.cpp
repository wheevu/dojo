#include "runner.h"

#include "diff.h"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

extern char** environ;

namespace judge {
namespace {

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

constexpr size_t kCaptureCap = 64 * 1024;           // per stream, bytes
constexpr long long kCompileTimeoutMs = 120 * 1000; // a compile has no business running longer
constexpr long long kDrainGraceMs = 1000;           // after a SIGKILL, stop draining pipes eventually
constexpr long long kGroupDrainWaitMs = 500;        // let launchd reap grandchildren before declaring an orphan

long long elapsedMs(const Clock::time_point from, const Clock::time_point to) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(to - from).count();
}

std::string join(const std::vector<std::string>& parts) {
    std::string out;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i != 0) {
            out += ' ';
        }
        out += parts[i];
    }
    return out;
}

// ---- interrupt handling -----------------------------------------------------
// The children run in their own process groups, so Ctrl-C on the judge would
// leave a spinning solution behind. Track the active group and kill it.

volatile sig_atomic_t gActiveGroup = 0;

void onInterrupt(int sig) {
    const pid_t pgid = static_cast<pid_t>(gActiveGroup);
    if (pgid > 0) {
        ::kill(-pgid, SIGKILL);
    }
    ::signal(sig, SIG_DFL);
    ::raise(sig);
}

void installInterruptHandlers() {
    static bool installed = false;
    if (installed) {
        return;
    }
    installed = true;
    struct sigaction action {};
    action.sa_handler = onInterrupt;
    sigemptyset(&action.sa_mask);
    ::sigaction(SIGINT, &action, nullptr);
    ::sigaction(SIGTERM, &action, nullptr);
    ::sigaction(SIGHUP, &action, nullptr);
}

// ---- child environment ------------------------------------------------------

std::vector<char*> childEnvironment() {
    static std::vector<std::string> store;
    static std::vector<char*> env;
    if (!env.empty()) {
        return env;
    }
    bool hasAsan = false;
    bool hasUbsan = false;
    for (char** entry = environ; entry != nullptr && *entry != nullptr; ++entry) {
        store.emplace_back(*entry);
        if (store.back().rfind("ASAN_OPTIONS=", 0) == 0) {
            hasAsan = true;
        }
        if (store.back().rfind("UBSAN_OPTIONS=", 0) == 0) {
            hasUbsan = true;
        }
    }
    // Deterministic sanitizer behaviour: report and exit(1) instead of aborting,
    // unless the caller already configured them.
    if (!hasAsan) {
        store.emplace_back("ASAN_OPTIONS=abort_on_error=0");
    }
    if (!hasUbsan) {
        store.emplace_back("UBSAN_OPTIONS=print_stacktrace=0");
    }
    env.reserve(store.size() + 1);
    for (std::string& value : store) {
        env.push_back(value.data());
    }
    env.push_back(nullptr);
    return env;
}

// ---- sanitizer diagnostics --------------------------------------------------

std::string extractSanitizerDiagnostic(const std::string& text) {
    static const char* const kMarkers[] = {
        "ERROR: AddressSanitizer",
        "ERROR: LeakSanitizer",
        "ERROR: UndefinedBehaviorSanitizer",
        "SUMMARY: AddressSanitizer",
        "SUMMARY: UndefinedBehaviorSanitizer",
        "runtime error:",
    };
    size_t hit = std::string::npos;
    for (const char* marker : kMarkers) {
        const size_t found = text.find(marker);
        if (found != std::string::npos && (hit == std::string::npos || found < hit)) {
            hit = found;
        }
    }
    if (hit == std::string::npos) {
        return {};
    }

    size_t lineStart = hit == 0 ? 0 : text.rfind('\n', hit - 1);
    lineStart = lineStart == std::string::npos ? 0 : lineStart + 1;

    std::string report;
    int lines = 0;
    for (size_t at = lineStart; at < text.size() && lines < 3; ++lines) {
        size_t end = text.find('\n', at);
        std::string line = text.substr(at, end == std::string::npos ? std::string::npos : end - at);
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (!report.empty()) {
            report += '\n';
        }
        report += line;
        if (end == std::string::npos) {
            break;
        }
        at = end + 1;
    }

    constexpr size_t kReportCap = 600;
    if (report.size() > kReportCap) {
        report = report.substr(0, kReportCap) + "...";
    }
    return report;
}

std::string canonicalOrAbsolute(const fs::path& path) {
    std::error_code ec;
    const fs::path canonical = fs::weakly_canonical(path, ec);
    if (!ec) {
        return canonical.string();
    }
    const fs::path absolute = fs::absolute(path, ec);
    if (!ec) {
        return absolute.string();
    }
    return path.string();
}

// ---- building ---------------------------------------------------------------

struct BuildResult {
    bool ok = false;
    std::string error;
};

BuildResult compile(const std::string& compiler,
                    const std::vector<std::string>& flags,
                    const std::string& source,
                    const std::string& output,
                    const Diag& diag) {
    std::vector<std::string> argv{compiler};
    argv.insert(argv.end(), flags.begin(), flags.end());
    argv.push_back(source);
    argv.push_back("-o");
    argv.push_back(output);
    diag("judge: compile: " + join(argv));

    const ChildResult child = runChild(argv, {}, kCompileTimeoutMs, diag);
    BuildResult result;
    if (!child.spawned) {
        result.error = "cannot run the compiler: " + child.error;
        return result;
    }
    if (child.timedOut) {
        result.error = "compilation timed out after " + std::to_string(kCompileTimeoutMs) + " ms";
        return result;
    }
    if (child.signaled || child.exitCode != 0) {
        std::string text = child.err;
        if (child.errTruncated) {
            text += "\n[compiler stderr truncated at " + std::to_string(kCaptureCap) + " bytes]";
        }
        if (text.empty()) {
            text = "the compiler exited " + std::to_string(child.exitCode) + " without diagnostics";
        }
        constexpr size_t kErrorCap = 4000;
        if (text.size() > kErrorCap) {
            text = text.substr(0, kErrorCap) + "\n[compiler output truncated]";
        }
        result.error = join(argv) + "\n" + text;
        return result;
    }
    result.ok = true;
    return result;
}

// ---- test discovery ---------------------------------------------------------

struct TestCase {
    std::string name;  // stem, e.g. "001"
    std::string inputPath;
    std::string outputPath;
};

bool discoverTests(const fs::path& problemDir, std::vector<TestCase>& tests, std::string& error) {
    const fs::path testsDir = problemDir / "tests";
    std::error_code ec;
    if (!fs::is_directory(testsDir, ec)) {
        error = "problem dir has no tests/ directory: " + testsDir.string();
        return false;
    }

    std::vector<fs::path> inputs;
    for (const fs::directory_entry& entry : fs::directory_iterator(testsDir, ec)) {
        if (ec) {
            error = "cannot read " + testsDir.string() + ": " + ec.message();
            return false;
        }
        if (entry.is_regular_file() && entry.path().extension() == ".in") {
            inputs.push_back(entry.path());
        }
    }
    std::sort(inputs.begin(), inputs.end());
    if (inputs.empty()) {
        error = "no tests/NNN.in files in " + testsDir.string();
        return false;
    }

    for (const fs::path& input : inputs) {
        fs::path expected = input;
        expected.replace_extension(".out");
        if (!fs::is_regular_file(expected, ec)) {
            error = "test input " + input.filename().string() + " has no matching " + expected.filename().string();
            return false;
        }
        tests.push_back(TestCase{input.stem().string(), input.string(), expected.string()});
    }
    return true;
}

// ---- JSON -------------------------------------------------------------------

std::string jsonEscape(const std::string& value) {
    std::string out;
    out.reserve(value.size() + 8);
    for (const char rawChar : value) {
        const unsigned char c = static_cast<unsigned char>(rawChar);
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            default:
                if (c < 0x20) {
                    char buffer[8];
                    std::snprintf(buffer, sizeof(buffer), "\\u%04x", c);
                    out += buffer;
                } else {
                    out += static_cast<char>(c);
                }
        }
    }
    return out;
}

std::string quoted(const std::string& value) {
    return "\"" + jsonEscape(value) + "\"";
}

}  // namespace

const char* statusName(TestStatus status) {
    switch (status) {
        case TestStatus::Pass: return "pass";
        case TestStatus::Fail: return "fail";
        case TestStatus::Timeout: return "timeout";
    }
    return "fail";
}

// ---- child supervision ------------------------------------------------------

ChildResult runChild(const std::vector<std::string>& argv,
                     const std::string& stdinPath,
                     long long timeoutMs,
                     const Diag& diag) {
    (void)diag;
    ChildResult result;
    if (argv.empty()) {
        result.error = "empty command";
        return result;
    }
    installInterruptHandlers();

    int inputFd = -1;
    if (!stdinPath.empty()) {
        inputFd = ::open(stdinPath.c_str(), O_RDONLY);
        if (inputFd < 0) {
            result.error = "cannot open stdin file " + stdinPath + ": " + std::strerror(errno);
            return result;
        }
    } else {
        inputFd = ::open("/dev/null", O_RDONLY);
        if (inputFd < 0) {
            result.error = std::string("cannot open /dev/null: ") + std::strerror(errno);
            return result;
        }
    }

    int outPipe[2] = {-1, -1};
    int errPipe[2] = {-1, -1};
    auto closeAll = [&]() {
        for (const int fd : {inputFd, outPipe[0], outPipe[1], errPipe[0], errPipe[1]}) {
            if (fd >= 0) {
                ::close(fd);
            }
        }
    };
    if (::pipe(outPipe) != 0 || ::pipe(errPipe) != 0) {
        result.error = std::string("cannot create pipes: ") + std::strerror(errno);
        closeAll();
        return result;
    }
    // The read ends must not block: the deadline is only re-checked between
    // drain calls, and a fast writer would otherwise keep the loop fed forever.
    ::fcntl(outPipe[0], F_SETFL, O_NONBLOCK);
    ::fcntl(errPipe[0], F_SETFL, O_NONBLOCK);

    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, inputFd, STDIN_FILENO);
    posix_spawn_file_actions_adddup2(&actions, outPipe[1], STDOUT_FILENO);
    posix_spawn_file_actions_adddup2(&actions, errPipe[1], STDERR_FILENO);
    posix_spawn_file_actions_addclose(&actions, inputFd);
    posix_spawn_file_actions_addclose(&actions, outPipe[0]);
    posix_spawn_file_actions_addclose(&actions, outPipe[1]);
    posix_spawn_file_actions_addclose(&actions, errPipe[0]);
    posix_spawn_file_actions_addclose(&actions, errPipe[1]);

    posix_spawnattr_t attributes;
    posix_spawnattr_init(&attributes);
    posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETPGROUP);
    posix_spawnattr_setpgroup(&attributes, 0);  // child leads a new group with pgid == child pid

    std::vector<char*> rawArgv;
    rawArgv.reserve(argv.size() + 1);
    for (const std::string& arg : argv) {
        rawArgv.push_back(const_cast<char*>(arg.c_str()));
    }
    rawArgv.push_back(nullptr);

    const Clock::time_point start = Clock::now();
    pid_t pid = -1;
    const int spawnCode = posix_spawnp(&pid, rawArgv[0], &actions, &attributes, rawArgv.data(), childEnvironment().data());
    posix_spawn_file_actions_destroy(&actions);
    posix_spawnattr_destroy(&attributes);

    ::close(inputFd);
    ::close(outPipe[1]);
    ::close(errPipe[1]);
    if (spawnCode != 0) {
        ::close(outPipe[0]);
        ::close(errPipe[0]);
        result.error = "cannot spawn " + argv[0] + ": " + std::strerror(spawnCode);
        return result;
    }

    result.spawned = true;
    result.pid = static_cast<int>(pid);
    gActiveGroup = static_cast<sig_atomic_t>(pid);

    bool outOpen = true;
    bool errOpen = true;
    bool killed = false;
    const Clock::time_point deadline = start + std::chrono::milliseconds(timeoutMs);
    const Clock::time_point hardDeadline = deadline + std::chrono::milliseconds(kDrainGraceMs);

    while ((outOpen || errOpen) && Clock::now() < hardDeadline) {
        if (!killed && Clock::now() >= deadline) {
            killed = true;
            ::kill(-pid, SIGKILL);
        }

        struct pollfd fds[2];
        int count = 0;
        int outIndex = -1;
        int errIndex = -1;
        if (outOpen) {
            outIndex = count;
            fds[count++] = {outPipe[0], POLLIN, 0};
        }
        if (errOpen) {
            errIndex = count;
            fds[count++] = {errPipe[0], POLLIN, 0};
        }
        if (::poll(fds, static_cast<nfds_t>(count), 50) < 0) {
            if (errno == EINTR) {
                continue;
            }
            if (!killed) {  // give up on this pipe set, but do not leave the child running
                killed = true;
                ::kill(-pid, SIGKILL);
            }
            break;
        }

        auto drain = [&](const int index, const int fd, std::string& sink, bool& truncated) {
            if (index < 0 || (fds[index].revents & (POLLIN | POLLHUP | POLLERR)) == 0) {
                return;
            }
            char buffer[16 * 1024];
            for (int chunks = 0; chunks < 8; ++chunks) {
                const ssize_t got = ::read(fd, buffer, sizeof(buffer));
                if (got > 0) {
                    const size_t room = sink.size() < kCaptureCap ? kCaptureCap - sink.size() : 0;
                    const size_t take = std::min(room, static_cast<size_t>(got));
                    sink.append(buffer, take);
                    if (take < static_cast<size_t>(got)) {
                        truncated = true;
                    }
                    continue;  // bounded: give the deadline a chance to fire
                }
                if (got == 0) {
                    ::close(fd);
                    if (fd == outPipe[0]) {
                        outOpen = false;
                    } else {
                        errOpen = false;
                    }
                } else if (errno != EAGAIN && errno != EINTR) {
                    ::close(fd);
                    if (fd == outPipe[0]) {
                        outOpen = false;
                    } else {
                        errOpen = false;
                    }
                }
                return;
            }
        };
        drain(outIndex, outPipe[0], result.out, result.outTruncated);
        drain(errIndex, errPipe[0], result.err, result.errTruncated);
    }

    if (outOpen) {
        ::close(outPipe[0]);
    }
    if (errOpen) {
        ::close(errPipe[0]);
    }

    int status = 0;
    // The pipes can close while the child is still alive (a spinner that closes
    // its streams, for example), so bound the reap with the same deadline and
    // kill the group before the final blocking wait.
    for (;;) {
        const pid_t reaped = ::waitpid(pid, &status, WNOHANG);
        if (reaped == pid) {
            break;
        }
        if (reaped < 0 && errno != EINTR) {
            break;
        }
        if (Clock::now() >= deadline) {
            if (!killed) {
                killed = true;
                ::kill(-pid, SIGKILL);
            }
            while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {
            }
            break;
        }
        ::usleep(1000);
    }
    result.ms = elapsedMs(start, Clock::now());
    if (WIFEXITED(status)) {
        result.exitCode = WEXITSTATUS(status);
    } else if (WIFSIGNALED(status)) {
        result.signaled = true;
        result.signal = WTERMSIG(status);
        result.exitCode = 128 + result.signal;
    }
    result.timedOut = killed;

    // Everything in the group should be gone now that the leader is reaped.
    const Clock::time_point drainStart = Clock::now();
    for (;;) {
        if (::kill(-pid, 0) == 0) {
            if (elapsedMs(drainStart, Clock::now()) > kGroupDrainWaitMs) {
                result.groupEmpty = false;
                break;
            }
            ::usleep(5000);
        } else {
            result.groupEmpty = errno == ESRCH;
            break;
        }
    }

    gActiveGroup = 0;
    return result;
}

// ---- problem run ------------------------------------------------------------

bool runProblem(const std::string& problemDirIn,
                const std::string& solutionIn,
                const RunOptions& options,
                const Diag& diag,
                Verdict& verdict,
                std::string& error) {
    std::error_code ec;
    const fs::path problemDir(problemDirIn);
    if (!fs::is_directory(problemDir, ec)) {
        error = "problem directory not found: " + problemDirIn;
        return false;
    }
    verdict.timeoutMs = options.timeoutMs;
    const fs::path solutionPath(solutionIn);
    if (!fs::is_regular_file(solutionPath, ec)) {
        error = "solution file not found: " + solutionIn;
        return false;
    }

    std::vector<TestCase> tests;
    if (!discoverTests(problemDir, tests, error)) {
        return false;
    }

    verdict.problem = problemDir.filename().empty() ? problemDirIn : problemDir.filename().string();
    verdict.solution = canonicalOrAbsolute(solutionPath);

    if (!fs::is_regular_file(problemDir / "problem.md", ec)) {
        diag("judge: warning: " + (problemDir / "problem.md").string() + " is missing (the problem statement is part of the problem dir contract)");
    }

    const bool hasHarness = fs::is_regular_file(problemDir / "harness.cpp", ec);
    const bool hasInterface = fs::is_regular_file(problemDir / "interface.h", ec);
    const bool harnessMode = hasHarness && hasInterface && !options.forceDirect;
    if (hasHarness && !hasInterface && !options.forceDirect) {
        diag("judge: warning: harness.cpp without interface.h in " + problemDir.string() + "; compiling the solution as a full program");
    }
    if (harnessMode) {
        diag("judge: mode: harness (" + (problemDir / "harness.cpp").string() + ")");
    } else if (options.forceDirect) {
        diag("judge: mode: direct (--direct)");
    } else {
        diag("judge: mode: direct (no harness.cpp in the problem dir)");
    }
    diag("judge: problem " + verdict.problem + ": " + std::to_string(tests.size()) + " test(s), per-test timeout " +
         std::to_string(options.timeoutMs) + " ms");

    const fs::path problemAbs = fs::path(canonicalOrAbsolute(problemDir));
    const fs::path solutionAbs = fs::path(canonicalOrAbsolute(solutionPath));

    // Work directory: <tmp>/dojo-judge-XXXXXX
    std::string tmpl = (fs::temp_directory_path(ec) / "dojo-judge-XXXXXX").string();
    std::vector<char> tmplBuffer(tmpl.begin(), tmpl.end());
    tmplBuffer.push_back('\0');
    const char* madeDir = ::mkdtemp(tmplBuffer.data());
    if (madeDir == nullptr) {
        error = std::string("cannot create a work directory: ") + std::strerror(errno);
        return false;
    }
    const fs::path workDir(madeDir);
    diag("judge: work dir: " + workDir.string());

    auto cleanup = [&]() {
        if (options.keepWorkDir) {
            diag("judge: keeping work dir " + workDir.string());
            return;
        }
        std::error_code cleanupEc;
        fs::remove_all(workDir, cleanupEc);
    };

    const std::string compiler = std::getenv("CXX") != nullptr ? std::getenv("CXX") : "clang++";
    const std::string stem = solutionAbs.stem().string();
    const std::string sanBin = (workDir / (stem + "-san.bin")).string();
    const std::string fastBin = (workDir / (stem + "-fast.bin")).string();

    std::string source = solutionAbs.string();
    std::vector<std::string> harnessFlags;
    if (harnessMode) {
        source = (problemAbs / "harness.cpp").string();
        harnessFlags.push_back("-DSOLUTION_FILE=\"" + solutionAbs.string() + "\"");
    }

    std::vector<std::string> sanFlags{"-std=c++17", "-fsanitize=address,undefined", "-g", "-O1", "-I" + problemAbs.string()};
    sanFlags.insert(sanFlags.end(), harnessFlags.begin(), harnessFlags.end());
    std::vector<std::string> fastFlags{"-std=c++17", "-O2", "-I" + problemAbs.string()};
    fastFlags.insert(fastFlags.end(), harnessFlags.begin(), harnessFlags.end());

    const BuildResult sanity = compile(compiler, sanFlags, source, sanBin, diag);
    if (!sanity.ok) {
        verdict.compiled = false;
        verdict.compileError = sanity.error;
        diag("judge: correctness build failed");
        cleanup();
        return true;
    }
    diag("judge: correctness build ok (address+undefined sanitizers)");

    const BuildResult timing = compile(compiler, fastFlags, source, fastBin, diag);
    if (!timing.ok) {
        verdict.compiled = false;
        verdict.compileError = timing.error;
        diag("judge: timing build failed");
        cleanup();
        return true;
    }
    diag("judge: timing build ok (-O2)");
    verdict.compiled = true;

    bool timingWarmed = false;

    for (const TestCase& test : tests) {
        TestResult row;
        row.test = test.name;
        long long ms = 0;
        bool timingRunNeeded = true;

        const ChildResult sanityRun = runChild({sanBin}, test.inputPath, options.timeoutMs, diag);
        if (!sanityRun.spawned) {
            row.status = TestStatus::Fail;
            row.reason = "spawn";
            timingRunNeeded = false;
            diag("judge: test " + test.name + ": cannot run: " + sanityRun.error);
        } else if (sanityRun.timedOut) {
            row.status = TestStatus::Timeout;
            row.reason = "timeout";
            row.outputTruncated = sanityRun.outTruncated;
            ms = sanityRun.ms;
            timingRunNeeded = false;  // the -O2 build of a hanging program hangs the same way
            diag("judge: test " + test.name + ": timeout after " + std::to_string(sanityRun.ms) +
                 " ms; killed process group " + std::to_string(sanityRun.pid) + " (process group empty: " +
                 (sanityRun.groupEmpty ? "yes" : "no") + ")");
        } else {
            const std::string sanitizerReport = extractSanitizerDiagnostic(sanityRun.err);
            if (!sanitizerReport.empty()) {
                if (verdict.sanitizerDiagnostic.empty()) {
                    verdict.sanitizerDiagnostic = sanitizerReport;
                }
                row.status = TestStatus::Fail;
                row.reason = "sanitizer";
                diag("judge: test " + test.name + ": sanitizer: " + sanitizerReport);
            } else if (sanityRun.signaled || sanityRun.exitCode != 0) {
                row.status = TestStatus::Fail;
                row.reason = "runtime";
                if (sanityRun.signaled) {
                    row.signal = sanityRun.signal;
                } else {
                    row.exitCode = sanityRun.exitCode;
                }
                const std::string how = sanityRun.signaled
                                            ? "killed by signal " + std::to_string(sanityRun.signal)
                                            : "exited " + std::to_string(sanityRun.exitCode);
                diag("judge: test " + test.name + ": process " + how);
            } else if (sanityRun.outTruncated) {
                row.status = TestStatus::Fail;
                row.reason = "output-limit";
                row.outputTruncated = true;
                diag("judge: test " + test.name + ": stdout exceeded the " + std::to_string(kCaptureCap) +
                     " byte capture cap");
            } else {
                std::ifstream expectedStream(test.outputPath, std::ios::binary);
                std::ostringstream expectedBuffer;
                expectedBuffer << expectedStream.rdbuf();
                const DiffResult diff = diffOutput(expectedBuffer.str(), sanityRun.out);
                if (diff.equal) {
                    row.status = TestStatus::Pass;
                    row.reason = "pass";
                    diag("judge: test " + test.name + ": pass");
                } else {
                    row.status = TestStatus::Fail;
                    row.reason = "mismatch";
                    LineMismatch mismatch;
                    mismatch.line = diff.line;
                    mismatch.expectedLine = diff.expectedLine;
                    mismatch.actualLine = diff.actualLine;
                    mismatch.note = diff.note;
                    row.mismatch = mismatch;
                    row.expectedPresent = diff.expectedPresent;
                    row.actualPresent = diff.actualPresent;
                    diag("judge: test " + test.name + ": " + diff.note);
                }
            }
            if (!sanityRun.groupEmpty) {
                diag("judge: test " + test.name + ": warning: the sanitizer run left processes behind its group");
            }
        }

        if (timingRunNeeded) {
            // The first exec of a freshly written binary pays dyld page-in and
            // code-signature validation, which would swamp the first test's ms.
            // Warm the timing binary once and measure from the second run.
            if (!timingWarmed) {
                timingWarmed = true;
                const ChildResult warm = runChild({fastBin}, test.inputPath, options.timeoutMs, diag);
                if (warm.spawned && warm.timedOut) {
                    row.status = TestStatus::Timeout;
                    row.reason = "timeout";
                    ms = warm.ms;
                    timingRunNeeded = false;
                    diag("judge: test " + test.name + ": timeout after " + std::to_string(warm.ms) +
                         " ms (timing build warm-up); killed process group " + std::to_string(warm.pid) +
                         " (process group empty: " + (warm.groupEmpty ? "yes" : "no") + ")");
                }
            }
        }

        if (timingRunNeeded) {
            const ChildResult timingRun = runChild({fastBin}, test.inputPath, options.timeoutMs, diag);
            row.outputTruncated = row.outputTruncated || timingRun.outTruncated;
            if (!timingRun.spawned) {
                ms = sanityRun.ms;
                diag("judge: test " + test.name + ": timing run could not start: " + timingRun.error);
            } else {
                ms = timingRun.ms;
                if (timingRun.timedOut) {
                    row.status = TestStatus::Timeout;
                    row.reason = "timeout";
                    diag("judge: test " + test.name + ": timeout after " + std::to_string(timingRun.ms) +
                         " ms (timing build); killed process group " + std::to_string(timingRun.pid) +
                         " (process group empty: " + (timingRun.groupEmpty ? "yes" : "no") + ")");
                } else if (!timingRun.groupEmpty) {
                    diag("judge: test " + test.name + ": warning: the timing run left processes behind its group");
                }
            }
        }

        row.ms = ms;
        switch (row.status) {
            case TestStatus::Pass: ++verdict.passed; break;
            case TestStatus::Fail: ++verdict.failed; break;
            case TestStatus::Timeout: ++verdict.timedOut; break;
        }
        verdict.totalMs += row.ms;
        verdict.results.push_back(row);
    }

    diag("judge: summary: " + std::to_string(verdict.passed) + " passed, " + std::to_string(verdict.failed) +
         " failed, " + std::to_string(verdict.timedOut) + " timed out");
    cleanup();
    return true;
}

// ---- verdict JSON -----------------------------------------------------------

std::string verdictToJson(const Verdict& verdict) {
    std::ostringstream out;
    out << "{\n";
    out << "  \"problem\": " << quoted(verdict.problem) << ",\n";
    out << "  \"solution\": " << quoted(verdict.solution) << ",\n";
    out << "  \"compiled\": " << (verdict.compiled ? "true" : "false") << ",\n";
    if (!verdict.compiled) {
        out << "  \"compileError\": " << quoted(verdict.compileError) << ",\n";
    }
    out << "  \"timeoutMs\": " << verdict.timeoutMs << ",\n";
    out << "  \"results\": [";
    for (size_t i = 0; i < verdict.results.size(); ++i) {
        const TestResult& row = verdict.results[i];
        out << (i == 0 ? "\n" : ",\n");
        out << "    {\"test\": " << quoted(row.test) << ", \"status\": " << quoted(statusName(row.status))
            << ", \"ms\": " << row.ms;
        if (!row.reason.empty()) {
            out << ", \"reason\": " << quoted(row.reason);
        }
        if (row.outputTruncated) {
            out << ", \"outputTruncated\": true";
        }
        if (row.exitCode.has_value()) {
            out << ", \"exitCode\": " << *row.exitCode;
        }
        if (row.signal.has_value()) {
            out << ", \"signal\": " << *row.signal;
        }
        if (row.expectedPresent.has_value()) {
            out << ", \"expectedPresent\": " << (*row.expectedPresent ? "true" : "false");
        }
        if (row.actualPresent.has_value()) {
            out << ", \"actualPresent\": " << (*row.actualPresent ? "true" : "false");
        }
        if (row.mismatch.has_value()) {
            const LineMismatch& mismatch = *row.mismatch;
            out << ", \"mismatch\": {\"line\": " << mismatch.line
                << ", \"expectedLine\": " << quoted(mismatch.expectedLine)
                << ", \"actualLine\": " << quoted(mismatch.actualLine)
                << ", \"note\": " << quoted(mismatch.note) << "}";
        }
        out << "}";
    }
    out << (verdict.results.empty() ? "],\n" : "\n  ],\n");
    if (!verdict.sanitizerDiagnostic.empty()) {
        out << "  \"sanitizerDiagnostic\": " << quoted(verdict.sanitizerDiagnostic) << ",\n";
    }
    out << "  \"summary\": {\"passed\": " << verdict.passed << ", \"failed\": " << verdict.failed
        << ", \"timedOut\": " << verdict.timedOut << ", \"totalMs\": " << verdict.totalMs << "}\n";
    out << "}\n";
    return out.str();
}

}  // namespace judge
