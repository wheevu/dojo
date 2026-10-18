# CS bank

Drill items for fundamentals, seeded from the DTL-style assessment format (coding plus
CS breadth in one sitting). Status values: `new`, `drilling`, `solid`.
The coach updates status at log time; edit freely.

This file is the active raw C++/Linux bank. For the full multi-bank catalog, start at [banks/index.md](banks/index.md).

| Area | Item | Status |
|---|---|---|
| Complexity | Big-O of the common patterns: two pointers, sliding window, binary search, heap ops | new |
| Complexity | Amortized cost of dynamic array growth and hash map rehash | new |
| Complexity | Space cost of recursion vs iteration, call stack depth | new |
| Arrays & hashing | When a hash map beats sorting, and vice versa | new |
| Arrays & hashing | Collision handling: chaining vs open addressing | new |
| Arrays & hashing | Prefix sums and when they apply | new |
| Two pointers / window | Fixed vs variable window, shrinking correctly | new |
| Two pointers / window | When two pointers requires sorted input | new |
| Binary search | Off-by-one: lower bound vs exact match templates | new |
| Binary search | Binary search on the answer space | new |
| Sorting | Stability, in-place, and what the standard library uses | new |
| Sorting | Quickselect for the kth element | new |
| Recursion | Base case design and pruning in backtracking | new |
| Recursion | Complexity of subsets and permutations | new |
| DP | Top-down vs bottom-up, memoization vs tabulation | new |
| DP | 1-D vs 2-D state, rolling arrays | new |
| Graphs | BFS vs DFS: choosing between them | new |
| Graphs | Topological sort and cycle detection | new |
| Trees | Traversal orders and where each is used | new |
| Heaps | Top-k with heap vs quickselect, priority queue costs | new |
| Bit manipulation | Common tricks: x & (x-1), xor pairing, bit masks | new |
| Bit manipulation | Two's complement and integer overflow | new |
| C++ | Pointers vs references, and when each | new |
| C++ | Stack vs heap, ownership, RAII | new |
| C++ | Undefined behavior: dangling pointers, overflow, uninitialized reads | new |
| C++ | const correctness, pass by value vs const reference | new |
| OOP & design | Interface vs abstract class, virtual destructors | new |
| OOP & design | SOLID worked through one small example | new |
| OS | Process vs thread, what a context switch costs | new |
| OS | Virtual memory, paging, TLB | new |
| OS | Deadlock: conditions and avoidance | new |
| Concurrency | Race conditions; mutex vs atomic | new |
| Concurrency | False sharing and why it matters for latency | new |
| Networks | TCP vs UDP, and when each is right | new |
| Networks | TCP handshake and teardown | new |
| Networks | Latency vs bandwidth in trading systems | new |
| Databases | Indexes: B-tree vs hash, when an index is ignored | new |
| Databases | Transactions and isolation levels | new |
| Testing | Unit vs integration: what to test at each layer | new |
| Testing | Reading a stack trace, bisecting a regression | new |

## Raw coding focus

This is the first active lane for independent C++ and Linux performance.
It is deliberately separate from AI and platform study.
The IDs mirror the existing Endava preparation bank at `~/Downloads/cpp-guidebook/endava-prep/drill-bank.md`.
These are prompts, not answers.
A row becomes `drilling` after a real attempt and `solid` only after an independent explanation or repair survives follow-up.

Suggested pilot: run the diagnostic first, then choose a small set of C++, Linux, blank-file, and project-defense items.
Do not treat the whole section as a quota.

### Diagnostic

| ID | Prompt | Pass condition | Status |
|---|---|---|---|
| D01 | Predict the output of a program with one `int` and a pointer, a reference, and a by-value function. | Predict all output, then name which names can mutate the object and why. This is rung `C01.1`. |
| D01b | Explain what a function does to a caller's object when it takes a by-value parameter versus a `const` reference. | Count the copies with a type that prints its own construction, and name the parameter type behind each line. This is rung `C01.2`. |
| D01c | Predict destruction order for a small class with nested scopes and an early return. | Predict every destruction line in order, then name the rule that produces the order. This is rung `C01.3`. |
| D02 | Trace `vector` invalidation and diagnose an undefined-behavior program. | Name the violated rule, repair it, and choose a tool that would expose the bug. | new |
| D03 | Diagnose a server that treats one `recv` as a complete message. | Cover partial reads, EOF, `EAGAIN`, framing, and a concrete repair. | new |
| D04 | Solve one unseen medium problem in C++ from a blank file. | Produce working code, complexity, edge cases, and tests. | new |
| D05 | Explain one selected systems project for five minutes, then answer invariant, failure, and test-limit follow-ups. | Avoid README recitation, name one limit, and make one live change. | new |

### C++17 core

| ID | Prompt | Pass condition | Status |
|---|---|---|---|
| C01 | Explain object lifetime and value versus reference semantics. | Pass a named rung: `C01.1` one object with several names, `C01.2` value versus borrow across a call, or `C01.3` destruction order. Status follows the roadmap rule per rung. | new |
| C02 | Predict output and mutations in code using pointers, references, `const`, and temporaries. | Explain every mutation and identify an invalid operation. | new |
| C03 | Explain RAII and the Rule of Zero, then repair a resource-owning class. | Show cleanup across early-return and exception paths. | new |
| C04 | Explain what `std::move` does and does not do, then trace a move constructor and moved-from object. | State the moved-from contract and test it. | new |
| C05 | Identify when `vector` operations invalidate pointers, references, and iterators. | Repair code that retains an invalid view across mutation. | new |
| C06 | Explain object slicing, virtual dispatch, virtual destructors, and the cost of polymorphism. | Predict behavior and choose a safe hierarchy. | new |
| C07 | Write a constrained generic function and compare overload resolution with template deduction. | Compile it, explain the constraint, and handle one failure case. | new |
| C08 | Trace stack unwinding and explain which destructors run when an exception leaves a scope. | Predict cleanup and identify an exception-safety boundary. | new |
| C09 | Diagnose undefined behavior and choose between warnings, sanitizers, GDB, and Valgrind. | Repair the bug and explain the evidence the chosen tool provides. | new |
| C10 | Explain data races, atomicity, happens-before, and when acquire/release is enough. | Diagnose a race and propose the smallest correct synchronization change. | new |
| C11 | Compare `vector`, `deque`, `map`, and `unordered_map` by complexity, invalidation, and failure cases. | Choose a container for two concrete workloads and defend the choice. | new |
| C12 | Explain compilation, linking, headers, translation units, and one-definition-rule failures. | Diagnose a small build or linker failure from first principles. | new |

### Linux systems

Linux execution items require a Linux environment.
On macOS, explanation and repair still count, but mark runtime verification as deferred.

| ID | Prompt | Pass condition | Status |
|---|---|---|---|
| L01 | Explain a file descriptor, its relationship to an open file description, and what `read`, `write`, and `close` do. | Trace descriptor ownership and the result of each operation. | new |
| L02 | Repair a loop that mishandles partial reads, partial writes, `EINTR`, `EAGAIN`, and EOF. | Handle every return path and preserve the remaining message state. | new |
| L03 | Trace `fork`, `exec`, and `wait`, including descriptor inheritance and zombie processes. | Identify ownership, cleanup, and process-state transitions. | new |
| L04 | Explain pipes, signals, signal-safety boundaries, and common shutdown mistakes. | Repair a shutdown path and name its race or leak risk. | new |
| L05 | Walk through TCP socket setup from `socket` to `accept`, `connect`, `send`, `recv`, and shutdown. | State the purpose of each call and the failure boundary. | new |
| L06 | Compare blocking and nonblocking sockets and explain why readiness does not guarantee a complete operation. | Diagnose a premature parse and propose a correct retry loop. | new |
| L07 | Compare level-triggered and edge-triggered `epoll` and state the drain-until-`EAGAIN` rule. | Explain how a missed drain causes a stall or busy loop. | new |
| L08 | Choose a debugging tool for a crash, leak, use-after-free, data race, or wrong result. | Give hypotheses, commands, and the evidence each tool would produce. | new |
| L09 | Explain a minimal Bash, Git, CMake, and Autotools workflow for diagnosing a C++ project. | Reproduce, narrow, fix, and verify one build or test failure. | new |

### Blank-file bridge

| ID | Prompt | Pass condition | Status |
|---|---|---|---|
| P01 | Implement FizzBuzz cleanly, then add tests and explain edge cases. | Compile, test, and state the input contract. | new |
| P02 | Count character or token frequencies while handling input and ownership cleanly. | Avoid unnecessary copies and explain complexity. | new |
| P03 | Implement a bounded queue with a clear contract, then discuss its thread-safe extension. | State blocking, full, empty, and shutdown behavior. | new |
| P04 | Parse line-oriented input when reads can split a message across multiple buffers. | Preserve partial input and handle malformed lines. | new |
| P05 | Implement a small LRU cache and defend its data structures and complexity. | Explain eviction, lookup, update, and boundary behavior. | new |
| P06 | Write a minimal event-loop component or explain why an implementation mishandles readiness. | Cover readiness, draining, backpressure, and shutdown. | new |

### Project defense

| ID | Prompt | Pass condition | Status |
|---|---|---|---|
| R01 | State the queue invariant, linearization point, and memory-ordering choices in `norn`. | Explain the invariant and one failure that would break it. | new |
| R02 | Draw `weir`'s event flow, backpressure boundary, and shutdown behavior. | Explain the write-ahead log, recovery assumption, and durability limit. | new |
| R03 | Explain `orda-book`'s price-time matching correctness, differential testing, and benchmark limits. | Name an invariant, a test strategy, and a measurement weakness. | new |
| R04 | Select one anchor project, modify one behavior live, and explain the change and its failure cases. | Make the change without assistance and verify it with a focused test or reasoning trace. | new |
