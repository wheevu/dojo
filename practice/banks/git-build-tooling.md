# Git, build, and tooling

These prompts support raw coding by making the feedback loop observable.
Use the repository's actual commands and preserve its invariants.

| ID | Mode | Difficulty | Prompt | Pass condition | Source | Status |
|---|---|---|---|---|---|---|
| OPS-001 | explain | foundation | Read a diff and identify behavior changes separately from formatting changes. | State the observable change, affected boundary, and missing test. | Git | new |
| OPS-002 | code | intermediate | Resolve a small merge or rebase conflict without discarding useful work. | Preserve both intended changes and verify the resulting tree. | Git | new |
| OPS-003 | debug | intermediate | Use `git bisect` or an equivalent search to find a regression. | Record the good and bad points, test command, and first bad commit. | Git | new |
| OPS-004 | explain | intermediate | Explain the difference between a working-tree change, an index change, and a commit. | Predict what each command would include or exclude. | Git | new |
| OPS-005 | debug | intermediate | Diagnose a CMake configure, compile, link, or test failure from first principles. | Isolate the failing stage and make one evidence-producing change. | CMake; local C++ guide | new |
| OPS-006 | explain | intermediate | Explain headers, translation units, object files, libraries, and link order. | Predict which change belongs in which compilation stage. | C++ Core Guidelines | new |
| OPS-007 | debug | advanced | Use compiler warnings or sanitizers to turn a vague failure into a precise diagnosis. | Capture the diagnostic, repair the cause, and rerun the focused check. | C++ Core Guidelines | new |
| OPS-008 | code | intermediate | Create a reproducible build command with a clean output directory. | Remove stale state and obtain the same result twice. | Build systems | new |
| OPS-009 | explain | intermediate | Read a CI log and separate environment failure from code failure. | Name the first meaningful divergence and the next useful check. | CI/Tooling | new |
| OPS-010 | design | intermediate | Define a release, rollback, and verification boundary for a small change. | State what can be reverted, what cannot, and how success is observed. | Development workflow | new |
