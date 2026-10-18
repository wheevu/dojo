# judge

A small C++17 CLI that answers one question about one solution file: does it pass the problem's tests, and did it do anything undefined while trying?

It compiles the solution twice, runs every test pair with a wall timeout it can actually enforce, diffs stdout with a narrow tolerance, and writes a verdict JSON to stdout.
No Qt, no network, no hidden state.
`posix_spawn` plus process groups, so a spinning or forking solution cannot outlive the run.

## Build

From the repo root, standalone:

```sh
cmake -S judge -B judge/build && cmake --build judge/build -j 8
./judge/build/judge --selftest
```

The same directory also configures inside the reviewer-app build, because the root `CMakeLists.txt` has a guarded `add_subdirectory(judge)`.
Nothing in `judge/CMakeLists.txt` reads a parent variable, so both layouts work unchanged.

## Run

```sh
./judge/build/judge run judge/problems/two-sum judge/problems/two-sum/solutions/correct.cpp
./judge/build/judge run judge/problems/two-sum solutions/wrong.cpp --timeout 2
./judge/build/judge run judge/problems/two-sum solutions/brute-reference.cpp --direct
```

- `run <problem-dir> <solution-file>` compiles, runs, and prints verdict JSON on stdout.
- `--timeout <seconds>` sets the per-test wall timeout (default 5, fractions allowed).
- `--direct` compiles the solution as a full stdin/stdout program even when the problem dir has a harness. Use it for reference implementations.
- `--keep` (or `JUDGE_KEEP=1`) leaves the temporary work directory, which holds both binaries and the compiler commands. `CXX` overrides the compiler, default `clang++`.

Exit codes: `0` when a run completed, pass or fail; `2` on usage or input errors (missing problem dir, no test pairs, unknown flag); `1` when `--selftest` finds a mismatch.
Human progress and diagnostics always go to stderr, so `judge run ... | jq` is safe.

## Problem dir contract

| Path | Meaning |
|---|---|
| `problem.md` | Statement, constraints, I/O format. The judge warns when it is missing but does not read it. |
| `tests/NNN.in` + `tests/NNN.out` | One input/output pair per test. Every `.in` needs its `.out`, otherwise the run is refused. |
| `interface.h` | The submission contract: needed includes plus the exact class and method signature in a comment. |
| `harness.cpp` | Optional driver. When present, the judge compiles only the harness, with `-DSOLUTION_FILE='"<absolute solution path>"'`. |
| optional | `selftest.tsv` for `judge --selftest`. |

With a harness, the harness does `#include "interface.h"`, then `#include SOLUTION_FILE`, then defines `main()`, so the submission only has to define the class, exactly like a synced NeetCode file.
`interface.h` deliberately does not declare `class Solution`: in one translation unit a declaration there plus the submission's definition would be a redefinition error.
The harness instead checks the signature with a `static_assert`, so a wrong or missing `twoSum` shows up as a readable compile error in the verdict.

Without a harness, the solution itself must be a full program reading stdin and writing stdout.

## Verdict JSON

```json
{
  "problem": "two-sum",
  "solution": "/abs/path/judge/problems/two-sum/solutions/wrong.cpp",
  "compiled": true,
  "results": [
    {"test": "001", "status": "fail", "ms": 2},
    {"test": "002", "status": "pass", "ms": 1}
  ],
  "sanitizerDiagnostic": "==123==ERROR: AddressSanitizer: heap-use-after-free ...",
  "summary": {"passed": 1, "failed": 1, "timedOut": 0, "totalMs": 3}
}
```

- `compileError` appears only when `compiled` is false, and holds the command plus the compiler's output.
- `sanitizerDiagnostic` appears only when a sanitizer reported, and holds the first report's opening lines.
- `outputTruncated` appears on a result only when a stream exceeded the capture cap.
- `ms` is the wall time of the `-O2` binary for that test.
- `totalMs` is the sum of the per-test `ms`.

`problem` is the problem directory's name and `solution` is its absolute path.

## Behaviour worth knowing

- Two builds per solution: `-std=c++17 -fsanitize=address,undefined -g -O1` for correctness, and `-std=c++17 -O2` for timing. A test result comes from the sanitized binary; `ms` comes from the `-O2` binary.
- The first run of the `-O2` binary is a warm-up that is discarded, because the first exec of a freshly written binary pays dyld page-in and signature validation, which would swamp one test's `ms`.
- A test whose sanitized run times out is not re-run under `-O2`; its `ms` is the time to the kill. A crash or a mismatch under the sanitized run still gets its `-O2` timing run, and the verdict status comes from the sanitized run.
- Timed out test: the child runs in its own process group (`POSIX_SPAWN_SETPGROUP`, `pgid = 0`), so the timeout kills the whole group with `kill(-pgid, SIGKILL)`. The judge then waits for the group to drain and reports `process group empty: yes|no` on stderr, which is the orphan check.
- Capture is bounded at 64 KiB per stream. Past that, the judge keeps draining and discarding, so an infinite printer fails as a captured-output case instead of hanging the judge.
- Diff tolerance: trailing whitespace per line and trailing blank lines are ignored. Everything else is exact, and the first differing line pair is printed to stderr as `mismatch at line N: expected "...", got "..."`.
- Sanitizers run with `ASAN_OPTIONS=abort_on_error=0` and `UBSAN_OPTIONS=print_stacktrace=0` unless the caller already set those variables, so a report ends in exit 1 with a full diagnostic rather than a bare abort.
- Leak detection is on by default, so a leaking solution fails. That is deliberate.
- `SIGINT`, `SIGTERM`, and `SIGHUP` on the judge kill the active child group before the judge exits, so Ctrl-C cannot orphan a spinning solution.

Manual orphan check after a timeout run, from the repo root:

```sh
pgrep -fl "infinite-san.bin"
```

## Fixtures and `--selftest`

`judge/problems/two-sum/` ships one problem and five solutions:

| Fixture | Expectation |
|---|---|
| `solutions/correct.cpp` | all three tests pass through the harness |
| `solutions/wrong.cpp` | fails on the first test, with the first differing line pair on stderr |
| `solutions/infinite.cpp` | every test is killed at the timeout, process group drained, no orphan |
| `solutions/uaf.cpp` | a heap-use-after-free report is captured in `sanitizerDiagnostic` and the test fails |
| `solutions/brute-reference.cpp` | all three tests pass when run `--direct` as a full program |

`selftest.tsv` is one tab-separated row per fixture: `<solution path>`, `<expectation>`, and an optional third column `harness` or `direct`.
Expectations are `pass`, `fail`, `timeout`, `sanitizer`, and `compile-error`.

`judge --selftest` runs each row, checks both the verdict and the specific evidence that row is supposed to prove (mismatch pair shown, process group drained, sanitizer line captured), and then re-execs the CLI once to prove stdout carries JSON only.
It exits 0 only when every check matches, prints expectations versus actuals on stderr, and prints a summary JSON on stdout.
The selftest uses a 2 s timeout so the deliberate hang does not dominate its wall time; the shipped default for `run` stays 5 s.

## Extensions not built here

- Per-problem custom checker: when a problem's answers are not comparable as text (multiple valid outputs, floating point, checker functions). The seam is `tests/NNN.out` plus `diffOutput`; a `checker.cpp` in the problem dir would be compiled once and consulted instead of the diff.
- Fuzz mode and the rival race: generate cases, race two submissions, and write the first mismatch under `failures/`. `brute-reference.cpp` is the oracle fixture for that wave.
- Hidden tests: a second test directory whose expected outputs are not readable next to the inputs.
