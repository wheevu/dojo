# Concurrency and performance

Use these prompts to practice correctness before optimization.
Every performance claim needs a workload, a measurement, and a limitation.

| ID | Mode | Difficulty | Prompt | Pass condition | Source | Status |
|---|---|---|---|---|---|---|
| CON-001 | explain | foundation | Explain the difference between a process, thread, task, and coroutine. | Give one scheduling, isolation, and failure example for each. | CS bank | new |
| CON-002 | design | intermediate | Choose between a thread, a process, and an async task for a workload. | State the isolation, cancellation, and failure requirements behind the choice. | C++ Core Guidelines | new |
| CON-003 | explain | intermediate | Define a thread's ownership boundary and lifetime. | Identify shared state, owning state, and the shutdown owner. | C++ Core Guidelines | new |
| CON-004 | debug | intermediate | Find a thread that outlives the object it captures. | Repair ownership and add a shutdown test or deterministic probe. | C++ Core Guidelines | new |
| CON-005 | explain | foundation | Explain what a mutex protects and what it does not protect. | Separate invariant protection from I/O, allocation, and lifetime. | CS bank | new |
| CON-006 | code | intermediate | Implement a bounded counter with a mutex and a condition variable. | Cover increment, wait, notify, shutdown, and spurious-wakeup reasoning. | Blank-file bridge | new |
| CON-007 | debug | advanced | Diagnose a deadlock from lock ordering and blocking operations. | Produce a wait-for graph and repair the lock or ownership design. | CS bank | new |
| CON-008 | explain | intermediate | Explain atomicity, synchronization, and visibility separately. | Give a data-race example and identify the missing happens-before edge. | C++ Core Guidelines | new |
| CON-009 | code | advanced | Implement a lock-free counter or flag and state its correctness limits. | Explain the memory order, modification order, and what the code does not guarantee. | C++ Core Guidelines | new |
| CON-010 | debug | advanced | Use ThreadSanitizer or a race detector to narrow a suspected data race. | Record the race report, causal hypothesis, repair, and rerun result. | C++ Core Guidelines | new |
| CON-011 | explain | advanced | Compare acquire/release ordering with sequential consistency for a stated algorithm. | Draw the happens-before edges and identify the weakest sufficient order. | C++ Core Guidelines | new |
| CON-012 | design | intermediate | Design cancellation and shutdown for a worker pool. | State how workers stop, how queued work is handled, and how errors propagate. | Concurrency bank | new |
| CON-013 | explain | intermediate | Explain false sharing with a layout that causes it. | Predict cache-line interaction and name a measurement that could disprove it. | CS bank | new |
| CON-014 | code | intermediate | Build a microbenchmark for a queue, cache, or allocator change. | Include a warm-up, baseline, workload description, and variance reporting. | Concurrency bank | new |
| CON-015 | measure | intermediate | Measure p50, p95, and p99 latency for a small workload. | Explain why one average hides the behavior and record the sampling method. | Performance bank | new |
| CON-016 | explain | intermediate | Distinguish throughput, latency, utilization, and queueing delay. | Use a concrete pipeline and identify the bottleneck. | Performance bank | new |
| CON-017 | design | intermediate | Add backpressure to a producer-consumer queue. | Define the high-water mark, blocking behavior, and overload response. | Blank-file bridge | new |
| CON-018 | debug | advanced | Diagnose a high-CPU event loop that spins without useful work. | Inspect readiness, draining, timers, and retry behavior; repair one cause. | Linux bank | new |
| CON-019 | explain | advanced | Explain cache locality, object layout, padding, and false sharing. | Predict likely behavior from layout and state what the benchmark cannot prove. | Performance bank | new |
| CON-020 | code | advanced | Optimize a data structure without changing its observable contract. | Compare correctness tests, allocation behavior, and measured operations. | C++ Core Guidelines | new |
| CON-021 | measure | advanced | Separate algorithmic improvement from compiler or hardware effects. | Control the workload and report the evidence for each explanation. | Benchmarks | new |
| CON-022 | debug | intermediate | Find a lock held across a blocking I/O operation. | Move ownership safely and verify shutdown and progress behavior. | Concurrency bank | new |
| CON-023 | design | advanced | Choose a queue discipline for fairness, latency, or throughput. | State ordering, starvation, overload, and failure behavior. | Systems bank | new |
| CON-024 | explain | advanced | Explain why a benchmark can improve while the real workload regresses. | Identify workload, compiler, cache, or distribution mismatch. | Benchmarks | new |
| CON-025 | design | advanced | Design a bounded retry policy with timeout, jitter, and idempotency. | State when retry is safe and what happens after exhaustion. | Backend bank | new |
