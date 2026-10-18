# Quant systems and data engineering

This bank covers the systems path into quantitative finance.
It deliberately excludes derivatives, stochastic calculus, and trading theory for now.

| ID | Mode | Difficulty | Prompt | Pass condition | Source | Status |
|---|---|---|---|---|---|---|
| QNT-001 | design | intermediate | Design an ingestion boundary for market or reference data. | State ordering, deduplication, schema, and late-data behavior. | Decision log; quant role context | new |
| QNT-002 | code | intermediate | Validate a time-series record for missing, duplicate, out-of-order, and malformed fields. | Produce a validation result with actionable error detail. | Data engineering | new |
| QNT-003 | explain | intermediate | Explain event time versus processing time and why the choice changes results. | Give a late-event example and the reconciliation rule. | Data engineering | new |
| QNT-004 | design | advanced | Make a replayable data pipeline with checkpoints and idempotent writes. | State restart behavior, duplicate handling, and replay guarantees. | Quant systems | new |
| QNT-005 | debug | advanced | Diagnose a backtest whose result changes when the input order changes. | Identify ordering, lookahead, timezone, or deduplication assumptions. | Quant systems | new |
| QNT-006 | explain | intermediate | Explain look-ahead bias, survivorship bias, and leakage in a backtest. | Point to each bias in a small pipeline and propose a control. | Quant systems | new |
| QNT-007 | code | advanced | Build a deterministic replay harness for a small event stream. | Fix time, randomness, and inputs while preserving observable behavior. | Testing bank | new |
| QNT-008 | design | intermediate | Design a data quality gate between ingestion and computation. | Define blocking, warning, quarantine, and recovery behavior. | Data engineering | new |
| QNT-009 | explain | intermediate | Compare columnar, row-oriented, and key-value storage for a data workload. | State scan, lookup, update, compression, and recovery trade-offs. | Database bank | new |
| QNT-010 | design | advanced | Design a storage layout for time-bounded, high-volume records. | State partition key, retention, query pattern, and deletion boundary. | Quant systems | new |
| QNT-011 | measure | advanced | Measure ingestion throughput, end-to-end latency, and data freshness separately. | Explain the clock boundaries and the failure each metric can hide. | Performance bank | new |
| QNT-012 | explain | intermediate | Explain how a service boundary changes replay, ownership, and recovery. | Compare a monolith, worker pipeline, and event-driven design. | Systems bank | new |
| QNT-013 | design | advanced | Design idempotent processing for a retried market-data message. | State deduplication key, retention, ordering, and late duplicate behavior. | Messaging patterns | new |
| QNT-014 | debug | advanced | Diagnose a discrepancy between two implementations of the same transformation. | Build a minimal differential case and identify the first divergent input. | `orda-book`; testing bank | new |
| QNT-015 | explain | advanced | Explain what a benchmark can and cannot establish about production latency. | Identify workload, environment, warm-up, and tail-sampling limits. | Quant role context; benchmarks | new |
