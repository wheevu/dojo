# Backend, data, and Python

These prompts are secondary to the raw C++/Linux lane.
Prefer contracts, failure behavior, and tests over tool names.

| ID | Mode | Difficulty | Prompt | Pass condition | Source | Status |
|---|---|---|---|---|---|---|
| BE-001 | design | foundation | Design an HTTP API for a small resource with explicit success and error responses. | Define method, path, request shape, response shape, and status codes. | Backend foundations | new |
| BE-002 | explain | foundation | Explain idempotency for a retryable write request. | State the idempotency key, duplicate behavior, and failure window. | Backend foundations | new |
| BE-003 | code | intermediate | Implement request validation and return structured errors. | Reject invalid input without leaking internal details. | FastAPI/backend patterns | new |
| BE-004 | debug | intermediate | Diagnose a service that times out while its dependency is slow. | Separate timeout, retry, cancellation, and partial-failure behavior. | Backend foundations | new |
| BE-005 | design | intermediate | Choose polling, streaming, or a queue for a dependent job. | State latency, ordering, retry, and backpressure trade-offs. | Backend foundations | new |
| BE-006 | explain | foundation | Explain transactions, isolation levels, and lost updates. | Give a concrete read-modify-write race and a prevention strategy. | Database bank | new |
| BE-007 | code | intermediate | Implement a paginated query with a stable ordering key. | Avoid duplicates and skips when records are inserted during paging. | Database bank | new |
| BE-008 | explain | intermediate | Compare a B-tree index, hash index, and full scan for a workload. | State lookup, range, write, and memory trade-offs. | Database bank | new |
| BE-009 | code | intermediate | Implement a retry helper with timeout, backoff, jitter, and idempotency. | Bound attempts and stop safely when the operation cannot be retried. | Backend foundations | new |
| BE-010 | design | advanced | Design a queue consumer for duplicate delivery and poison messages. | Define acknowledgement, retry, dead-letter, and ordering behavior. | Messaging patterns | new |
| BE-011 | explain | intermediate | Explain cache-aside, write-through, and invalidation strategies. | Identify stale-read and failure behavior for each strategy. | Backend foundations | new |
| BE-012 | code | intermediate | Serialize and deserialize a versioned data record. | Handle unknown fields, malformed input, and backward compatibility. | Data engineering | new |
| BE-013 | design | intermediate | Design a schema migration that can be deployed while old code still runs. | State compatibility order, rollback, and data-loss boundaries. | Database bank | new |
| BE-014 | code | foundation | Write a Python function with type annotations, explicit errors, and focused tests. | Run the tests and explain the public contract. | Python | new |
| BE-015 | code | intermediate | Build a small Python service boundary around a pure function or local store. | Separate domain logic from I/O and test both failure paths. | FastAPI/backend patterns | new |
| BE-016 | explain | intermediate | Explain Python packaging, virtual environments, and dependency pinning. | Identify how a clean install differs from an inherited shell environment. | Development environment | new |
| BE-017 | code | intermediate | Write a CLI or script that fails clearly on bad input and missing dependencies. | Produce deterministic output, useful diagnostics, and a non-zero failure path. | Tooling | new |
| BE-018 | design | advanced | Design authentication and authorization boundaries for a service. | State identity, permission, token lifetime, and secret handling. | Security | new |
| BE-019 | explain | intermediate | Explain structured logs, metrics, traces, and correlation IDs. | Choose one signal for each debugging question and avoid sensitive data. | Observability | new |
| BE-020 | code | intermediate | Add health, readiness, and liveness checks to a small service contract. | Distinguish process health from dependency readiness. | Backend foundations | new |
| BE-021 | design | advanced | Design graceful shutdown for an HTTP service with background workers. | Stop intake, drain or cancel work, release resources, and report termination. | Concurrency bank | new |
| BE-022 | code | intermediate | Validate a configuration object and reject unsafe defaults. | Cover missing, malformed, contradictory, and secret-bearing values. | Configuration | new |
| BE-023 | explain | intermediate | Compare a local SQLite workflow with a production database workflow. | Name transaction, concurrency, migration, and observability differences. | Database bank | new |
| BE-024 | design | advanced | Design a data pipeline stage with input, output, quality checks, and retry behavior. | Make partial failure and replay visible. | Data engineering | new |
| BE-025 | explain | advanced | Explain how to test a service boundary without coupling tests to internal implementation. | Use contract, integration, and black-box evidence appropriately. | Testing bank | new |
