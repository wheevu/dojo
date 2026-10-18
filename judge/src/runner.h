// runner.h - compile, run, and verdict assembly for the dojo judge.
//
// Everything human-readable goes through the Diag callback (the CLI points it
// at stderr); the verdict struct is the only thing that becomes stdout JSON.
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace judge {

enum class TestStatus { Pass, Fail, Timeout };

// First differing line of an output comparison, carried through to the verdict
// so the UI can show the mismatch instead of a generic failure.
struct LineMismatch {
    int line = 0;  // 1-based
    std::string expectedLine;
    std::string actualLine;
    std::string note;  // one-line human summary
};

struct TestResult {
    std::string test;  // test file stem, e.g. "001"
    TestStatus status = TestStatus::Fail;
    long long ms = 0;
    bool outputTruncated = false;
    // Why this case ended the way it did: "pass", "mismatch", "runtime",
    // "sanitizer", "output-limit", "timeout", or "spawn". Reporting only; the
    // status above is still the decision.
    std::string reason;
    std::optional<int> exitCode;  // set when the process exited on its own
    std::optional<int> signal;    // set when the process was killed by a signal
    std::optional<bool> expectedPresent;  // mismatch only: expected output had this line
    std::optional<bool> actualPresent;    // mismatch only: submitted output had this line
    std::optional<LineMismatch> mismatch;
};

struct Verdict {
    std::string problem;
    std::string solution;
    bool compiled = false;
    std::string compileError;  // set only when compiled is false
    std::vector<TestResult> results;
    std::string sanitizerDiagnostic;  // first sanitizer report, when one was seen
    int passed = 0;
    int failed = 0;
    int timedOut = 0;
    long long totalMs = 0;
    long long timeoutMs = 5000;  // the per-test wall limit this run used
};

struct RunOptions {
    long long timeoutMs = 5000;  // per-test wall timeout
    bool forceDirect = false;    // compile the solution as a full program even when a harness exists
    bool keepWorkDir = false;    // leave the temporary work directory in place
};

using Diag = std::function<void(const std::string&)>;

// Result of one supervised child process.
struct ChildResult {
    bool spawned = false;
    std::string error;  // spawn-level failure, e.g. missing executable
    int pid = 0;        // child pid, which is also its process group id
    int exitCode = 0;
    bool signaled = false;
    int signal = 0;
    bool timedOut = false;
    long long ms = 0;
    std::string out;
    std::string err;
    bool outTruncated = false;
    bool errTruncated = false;
    bool groupEmpty = true;  // false when a process outlived the reaped child
};

// Spawns argv with a new process group, stdout/stderr captured up to a fixed
// cap, stdin from stdinPath (empty means /dev/null), and a wall timeout that
// kills the whole group with SIGKILL.
ChildResult runChild(const std::vector<std::string>& argv,
                     const std::string& stdinPath,
                     long long timeoutMs,
                     const Diag& diag);

// False return means the request itself was unusable (bad problem dir, no test
// pairs, missing solution file) and `error` says why. A solution that fails to
// compile or fails its tests is a completed run: true, with verdict.compiled or
// verdict.results carrying the outcome.
bool runProblem(const std::string& problemDir,
                const std::string& solutionFile,
                const RunOptions& options,
                const Diag& diag,
                Verdict& verdict,
                std::string& error);

std::string verdictToJson(const Verdict& verdict);

const char* statusName(TestStatus status);

}  // namespace judge
