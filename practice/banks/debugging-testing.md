# Debugging, testing, and QA

Use these prompts to practice finding evidence before proposing a fix.
A passing happy-path test is not proof of correctness.

| ID | Mode | Difficulty | Prompt | Pass condition | Source | Status |
|---|---|---|---|---|---|---|
| DBG-001 | debug | foundation | Reproduce a bug from a vague report and write a minimal failing case. | Preserve the failure, remove irrelevant setup, and record the exact trigger. | Effective Software Testing | new |
| DBG-002 | explain | foundation | Read a stack trace from the first relevant frame outward. | Name the failing operation, caller contract, and next diagnostic step. | Testing bank | new |
| DBG-003 | debug | foundation | Use a debugger to inspect a wrong-result bug without changing the program first. | State observations, hypothesis, experiment, and conclusion separately. | Local C++ guide | new |
| DBG-004 | debug | intermediate | Bisect a regression across commits while preserving the failing case. | Identify the first bad commit and verify it against the same input. | Git bank | new |
| DBG-005 | explain | intermediate | Turn an intermittent failure into a deterministic or reproducible probe. | Identify hidden timing, randomness, ordering, or shared-state causes. | Testing bank | new |
| DBG-006 | debug | intermediate | Diagnose a memory leak and choose between instrumentation, sanitizer, and allocator inspection. | Explain the evidence each tool would provide and verify the repair. | C++ Core Guidelines | new |
| DBG-007 | debug | intermediate | Find a use-after-free or dangling reference in a small C++ program. | Identify the owner, invalidation point, and lifetime repair. | C++ Core Guidelines | new |
| DBG-008 | debug | advanced | Find an iterator or reference invalidated by container mutation. | Reproduce the invalid view, repair ownership, and add a regression test. | C++ Core Guidelines | new |
| DBG-009 | debug | advanced | Diagnose a data race from a failure report and design a minimal race probe. | Explain the conflicting accesses and missing synchronization. | C++ Core Guidelines | new |
| DBG-010 | explain | intermediate | Explain the difference between a unit test, integration test, contract test, and end-to-end test. | Give a failure each test level is meant to expose. | QA foundations | new |
| DBG-011 | code | foundation | Turn a requirement into unit, integration, and negative test cases. | Cover success, boundary, invalid input, and dependency failure. | QA foundations | new |
| DBG-012 | code | intermediate | Write a table-driven test suite for a parser or state machine. | Include empty, one, many, malformed, and repeated inputs. | Testing bank | new |
| DBG-013 | debug | intermediate | Find why a test passes while the real boundary fails. | Compare assumptions, input generation, timing, and environment. | Testing bank | new |
| DBG-014 | explain | intermediate | Choose between a mock, fake, stub, and real dependency for a test. | State the contract being preserved and the behavior being controlled. | QA foundations | new |
| DBG-015 | code | intermediate | Write a focused regression test for a fixed crash, wrong result, or data loss bug. | Prove the test fails before the fix and passes after it. | Testing bank | new |
| DBG-016 | code | advanced | Design a property-based test for a parser, queue, or round-trip transformation. | State the invariant and include a deterministic failing seed when possible. | Property testing | new |
| DBG-017 | code | advanced | Write a small fuzz harness for a text or binary parser. | Define seed corpus, invariants, crash handling, and stopping condition. | Fuzzing | new |
| DBG-018 | explain | advanced | Explain what mutation testing can and cannot reveal. | Identify a surviving mutant and explain whether it matters. | Mutation testing | new |
| DBG-019 | debug | intermediate | Use compiler warnings and sanitizers to narrow a UB report. | Map each diagnostic to a source-level lifetime or bounds violation. | C++ Core Guidelines | new |
| DBG-020 | debug | intermediate | Analyze a CI failure that passes locally. | Compare toolchain, environment, dependencies, timing, and test selection. | CI/Tooling | new |
| DBG-021 | code | intermediate | Create a reproducible bug report with expected, actual, evidence, and impact. | Another engineer can reproduce it without asking for hidden context. | QA foundations | new |
| DBG-022 | explain | intermediate | Separate a product defect from a test defect or an incorrect requirement. | Trace the failing contract to its owning layer. | QA foundations | new |
| DBG-023 | code | advanced | Add structured logging around a failing request or job. | Capture correlation, state transitions, errors, and useful timing without secrets. | Observability | new |
| DBG-024 | debug | advanced | Diagnose a failure that disappears when logging or debug code is added. | Identify observer effects and produce a lower-perturbation probe. | Testing bank | new |
| DBG-025 | explain | intermediate | Design a test oracle for a result that is difficult to calculate directly. | Use an independent property, reference, or differential result. | Testing bank | new |
| DBG-026 | code | intermediate | Test a queue or worker for shutdown, cancellation, and partial work. | State exactly what happens to queued, active, and failed items. | Concurrency bank | new |
| DBG-027 | debug | advanced | Diagnose a timeout that could come from I/O, locking, retries, or an infinite loop. | Rank hypotheses and choose the smallest timing or tracing experiment. | Local C++ guide | new |
| DBG-028 | code | advanced | Add a deterministic test harness around a nondeterministic component. | Control time, randomness, and external effects while preserving real behavior. | Testing bank | new |
| DBG-029 | explain | advanced | Explain test pyramid, contract testing, and integration trade-offs for a service boundary. | Select a level based on failure cost, not test count. | QA foundations | new |
| DBG-030 | design | advanced | Create a postmortem template for a software failure with contributing conditions. | Capture timeline, impact, root causes, detection, recovery, and prevention. | QA foundations | new |
