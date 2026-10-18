# Project defense

These prompts use existing projects as learning laboratories.
They are not project-building assignments and they do not reward larger repositories.

| ID | Mode | Difficulty | Prompt | Pass condition | Source | Status |
|---|---|---|---|---|---|---|
| PRJ-001 | defend | intermediate | Explain `norn`'s queue invariant and linearization point without opening the README. | State the invariant, one operation trace, and one violation that would break it. | `norn` | new |
| PRJ-002 | defend | advanced | Explain `norn`'s reclamation boundary and the failure if reclamation happens too early. | Distinguish safe reclamation, unsafe reclamation, and the evidence a test would need. | `norn` | new |
| PRJ-003 | debug | advanced | Trace a data race or ordering bug in a queue or reclamation path. | Produce a minimal schedule, identify the missing ordering, and propose a repair. | `norn` | new |
| PRJ-004 | design | advanced | Redesign one `norn` interface for a different ownership or concurrency contract. | State the invariant, API impact, migration, and test changes. | `norn` | new |
| PRJ-005 | defend | intermediate | Explain `weir`'s event flow, backpressure boundary, and shutdown sequence. | Include the data path, queue boundary, and one overload case. | `weir` | new |
| PRJ-006 | defend | advanced | Explain `weir`'s write-ahead log and crash-recovery assumptions. | State what survives a crash, what does not, and where durability is claimed. | `weir` | new |
| PRJ-007 | debug | advanced | Diagnose a partial-read or framing failure in an event-driven service. | Trace the state machine, repair one path, and identify the missing test. | `weir` | new |
| PRJ-008 | measure | advanced | Design a load test for an event-ingestion service. | State workload, backpressure, latency, throughput, and failure metrics. | `weir` | new |
| PRJ-009 | defend | intermediate | Explain `orda-book`'s price-time matching invariant and ordering rule. | Trace one order lifecycle and name a malformed or duplicate input. | `orda-book` | new |
| PRJ-010 | defend | advanced | Explain `orda-book`'s differential testing and benchmark limits. | State what is compared, what is measured, and what the evidence cannot establish. | `orda-book` | new |
| PRJ-011 | debug | advanced | Find a correctness risk in a compact order-book data structure. | Reproduce the risk, repair it, and add a focused regression test. | `orda-book` | new |
| PRJ-012 | defend | advanced | Explain `charlatan`'s kernel/userspace boundary and validation contract. | Name the ABI, input trust boundary, and what the smoke test proves. | `charlatan` | new |
| PRJ-013 | design | advanced | Change one `charlatan` interface while preserving its validation contract. | State compatibility, failure behavior, and verification evidence. | `charlatan` | new |
| PRJ-014 | defend | intermediate | Explain `raft-kv`'s persistence and recovery boundary without claiming more than the tests prove. | State the invariant, recovery path, and one unverified assumption. | `raft-kv` | new |
| PRJ-015 | defend | intermediate | Explain which part of a Rust systems project is relevant to a C++/Linux discussion and why. | Separate transferable design knowledge from language-specific implementation. | `raft-kv`; current goals | new |
| PRJ-016 | defend | advanced | Compare two systems projects by invariant, failure model, test strategy, and performance claim. | Give a fair comparison and name what cannot be compared. | Project index | new |
| PRJ-017 | design | advanced | Choose one existing project to change live and define the smallest useful modification. | Specify behavior, invariant, failure case, and focused verification before editing. | Project index | new |
| PRJ-018 | explain | advanced | Name one design decision you would change in an existing project. | Explain the cost, migration, compatibility, and evidence needed to justify it. | Project index | new |
| PRJ-019 | defend | advanced | Explain which parts of a selected project you can modify without assistance. | Demonstrate the boundary with a small live change or a precise code-reading trace. | Endava prep; project index | new |
| PRJ-020 | design | advanced | Write a five-minute project walkthrough that ends with limits and next questions. | Cover problem, data flow, invariant, failure, tests, limitation, and improvement. | Endava prep | new |
