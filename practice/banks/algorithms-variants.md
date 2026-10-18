# Algorithms and implementation variants

These prompts add reasoning, proof, implementation, and testing around the NeetCode 150.
They do not duplicate every catalog problem.

| ID | Mode | Difficulty | Prompt | Pass condition | Source | Status |
|---|---|---|---|---|---|---|
| ALG-001 | explain | foundation | Choose between a hash map, sorting, and a binary search for a stated workload. | Give a complexity argument and name the workload that changes the answer. | NeetCode 150; CS bank | new |
| ALG-002 | code | foundation | Implement frequency counting for a stream with a bounded alphabet. | Produce a tested implementation and state the space bound. | NeetCode 150 | new |
| ALG-003 | explain | intermediate | Prove that a two-pointer invariant remains true after each movement. | State the invariant, termination condition, and one counterexample. | CS bank | new |
| ALG-004 | debug | intermediate | Find why a sliding-window solution fails on an empty or single-element input. | Repair the implementation and add the missing boundary tests. | NeetCode 150 | new |
| ALG-005 | code | intermediate | Implement lower-bound and exact-match binary searches with distinct contracts. | Both searches pass shared edge cases and preserve the caller's index convention. | NeetCode 150 | new |
| ALG-006 | explain | intermediate | Explain binary search on the answer space and identify the monotonic predicate. | Return a valid search interval and defend the lower and upper bounds. | CS bank | new |
| ALG-007 | code | intermediate | Implement stable partition or stable filtering without relying on an unstated library guarantee. | Test order preservation and explain the extra space or time cost. | Sorting; CS bank | new |
| ALG-008 | measure | intermediate | Compare two sorting strategies on a workload with duplicates and a small key range. | Report input size, comparisons or time, and the benchmark limitation. | NeetCode 150 | new |
| ALG-009 | code | foundation | Implement a singly linked list with an explicit empty-state contract. | Cover construction, traversal, insertion, deletion, and invalid operations. | NeetCode 150 | new |
| ALG-010 | debug | intermediate | Repair a linked-list reversal that loses the original head or corrupts an already-reversed node. | Preserve the invariant and verify with a trace and tests. | NeetCode 150 | new |
| ALG-011 | code | intermediate | Implement an LRU structure from scratch and state its synchronization boundary. | Explain eviction, lookup, update, and what happens under concurrent use. | NeetCode 150 | new |
| ALG-012 | design | intermediate | Choose between a queue, deque, and ring buffer for a bounded producer. | State capacity, full, empty, and shutdown behavior. | NeetCode 150; Blank-file bridge | new |
| ALG-013 | code | intermediate | Implement iterative and recursive tree traversal, then compare stack behavior. | Produce equivalent output and explain the space difference. | NeetCode 150 | new |
| ALG-014 | explain | intermediate | Explain how a lowest-common-ancestor algorithm changes with a general tree versus a BST. | State the required metadata and the invariant behind the answer. | NeetCode 150 | new |
| ALG-015 | code | intermediate | Implement a topological sort and detect a cycle. | Explain ordering, visited-state meaning, and cycle evidence. | NeetCode 150 | new |
| ALG-016 | design | intermediate | Choose BFS, DFS, Dijkstra, or a union-find structure for a graph workload. | Compare at least one correctness reason and one cost difference. | NeetCode 150; CS bank | new |
| ALG-017 | code | intermediate | Implement a priority queue workflow for merge, scheduling, or top-k work. | State comparator semantics, ties, and complexity. | NeetCode 150 | new |
| ALG-018 | explain | advanced | Explain why a median stream needs two heaps or an ordered structure. | Maintain the invariant through insertion and explain the cost. | NeetCode 150 | new |
| ALG-019 | code | intermediate | Implement a memoized recurrence and then convert it to an iterative form. | Prove both forms compute the same result and name the state space. | NeetCode 150 | new |
| ALG-020 | explain | intermediate | Distinguish a one-dimensional, two-dimensional, and rolling-array DP state. | Draw the dependency graph and state the memory reduction. | NeetCode 150 | new |
| ALG-021 | debug | advanced | Find a state-transition bug in a DP implementation that reuses the same cell incorrectly. | Add a trace that exposes the bug, repair it, and test the boundary. | NeetCode 150 | new |
| ALG-022 | code | intermediate | Generate subsets or combinations without duplicating results. | State the base case, ordering rule, and pruning condition. | NeetCode 150 | new |
| ALG-023 | explain | advanced | Compare backtracking, branch-and-bound, and greedy choice for a stated problem. | Identify which property makes the greedy choice valid or invalid. | NeetCode 150; CS bank | new |
| ALG-024 | code | intermediate | Merge sorted intervals and handle touching, contained, and empty ranges. | Test ordering and equality boundaries and state the scan invariant. | NeetCode 150 | new |
| ALG-025 | code | intermediate | Implement a parser for a small line-oriented or expression format. | Define grammar, error cases, and termination explicitly. | Blank-file bridge | new |
| ALG-026 | debug | intermediate | Diagnose an off-by-one in a subarray or prefix-sum solution. | Repair the index convention and test zero, one, and many elements. | NeetCode 150 | new |
| ALG-027 | explain | foundation | Explain amortized growth for a dynamic array and a hash table. | State the potential function or intuitive accounting and its limits. | CS bank | new |
| ALG-028 | code | advanced | Implement a data structure that supports a workload's operations within a stated bound. | Give a complete contract, complexity table, and focused tests. | NeetCode 150 | new |
| ALG-029 | design | advanced | Refactor a slow solution by changing the data structure rather than adding a special case. | Demonstrate the improved operation costs and preserve correctness. | NeetCode 150 | new |
| ALG-030 | measure | intermediate | Compare a brute-force solution with an optimized solution on a generated input family. | Report the input sizes, measurements, and the point where the conclusion changes. | CS bank | new |
| ALG-031 | explain | intermediate | State and verify a loop invariant for a nontrivial greedy algorithm. | Prove progress, preservation, and termination without assuming the result. | CS bank | new |
| ALG-032 | debug | advanced | Find a subtle mutation bug in a container-heavy algorithm. | Identify the invalid view, reproduce it minimally, and repair ownership or iteration. | C++ Core Guidelines | new |
| ALG-033 | code | intermediate | Implement a stable grouping operation and explain its ordering contract. | Test hash collisions, empty groups, and input preservation. | NeetCode 150 | new |
| ALG-034 | explain | advanced | Compare a graph traversal that stores visited nodes with one that stores edge states. | Explain where each fails and which failure is observable. | NeetCode 150 | new |
| ALG-035 | code | intermediate | Convert a recursive tree algorithm to an iterative stack or queue version. | Preserve traversal order and explain the state that replaces recursion. | NeetCode 150 | new |
| ALG-036 | design | advanced | Choose a data structure for a stream with updates, range queries, or top-k constraints. | State the invariants, update cost, query cost, and memory cost. | CS bank | new |
| ALG-037 | debug | intermediate | Diagnose a solution that passes examples but violates a stated constraint. | Derive a counterexample, repair the solution, and add the regression case. | NeetCode 150 | new |
| ALG-038 | code | advanced | Implement a small cache with an explicit eviction and invalidation contract. | Test hit, miss, eviction, stale entry, and boundary behavior. | LRU; Blank-file bridge | new |
| ALG-039 | explain | advanced | Explain why a metaprogramming or generic implementation is not automatically faster. | Compare specialization, code size, compile cost, and runtime evidence. | C++ Core Guidelines | new |
| ALG-040 | design | advanced | Design a small test oracle for a nondeterministic or stateful algorithm. | Make the oracle deterministic without copying the implementation's bug. | Testing bank | new |
