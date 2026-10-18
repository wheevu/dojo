# AI and platform engineering

This bank is opt-in and deferred by default.
The Endava role closed, so these prompts are a broad engineering reference rather than the active training lane.
Focus on production behavior, evaluation, data, security, and operations rather than collecting framework names.

| ID | Mode | Difficulty | Prompt | Pass condition | Source | Status |
|---|---|---|---|---|---|---|
| AI-001 | design | intermediate | Design a service boundary for an AI-backed feature. | Separate domain logic from model calls, retrieval, storage, and presentation. | AI role matrix | deferred |
| AI-002 | code | intermediate | Build a small API with a deterministic fake model and a real-provider seam. | Test the contract without requiring a network call. | Backend bank | deferred |
| AI-003 | explain | foundation | Explain the difference between model output, application behavior, and user-visible quality. | Define a measurable oracle for one workflow. | AI role matrix | deferred |
| AI-004 | design | intermediate | Design a retrieval pipeline with ingestion, chunking, indexing, ranking, and citation boundaries. | State failure behavior for every stage. | RAG; local context | deferred |
| AI-005 | code | intermediate | Build a small retrieval evaluation set with expected evidence and relevance labels. | Measure retrieval independently from generation. | MLflow evaluation docs | deferred |
| AI-006 | explain | intermediate | Explain why an LLM-as-judge result needs calibration, examples, and human review. | State at least two failure modes and a validation plan. | MLflow evaluation docs | deferred |
| AI-007 | code | advanced | Add regression tests for a prompt, tool, or retrieval change. | Show the old failure, the changed behavior, and the pass condition. | Testing bank | deferred |
| AI-008 | design | intermediate | Design a human-review queue for uncertain or consequential outputs. | Define escalation, ownership, audit, and resolution states. | Local AI practice | deferred |
| AI-009 | explain | intermediate | Explain tool permissions, least privilege, and sandboxing for an agent. | Identify what each tool may read, write, invoke, and disclose. | Security | deferred |
| AI-010 | design | advanced | Design an approval boundary for a tool that changes production state. | Make dry-run, confirmation, rollback, and audit explicit. | Security; backend bank | deferred |
| AI-011 | code | intermediate | Validate structured tool input and reject malformed or unexpected arguments. | Preserve a clear error contract and test hostile input shapes. | Backend bank | deferred |
| AI-012 | explain | intermediate | Explain prompt injection through retrieved text, tool output, and user content. | Separate untrusted data from instructions and state the control point. | Security | deferred |
| AI-013 | design | intermediate | Design logging and tracing for an AI request. | Capture model, prompt version, retrieval source, tool calls, latency, and outcome without secrets. | Observability | deferred |
| AI-014 | code | intermediate | Add metrics for latency, token use, cost, errors, and quality proxy. | Define labels and aggregation boundaries. | OpenTelemetry; observability | deferred |
| AI-015 | explain | intermediate | Explain cache keys, model-version changes, and stale responses in an AI service. | State invalidation and reproducibility behavior. | AI role matrix | deferred |
| AI-016 | design | intermediate | Design a retry policy around a model or tool call. | Distinguish safe retries, timeouts, cancellation, and duplicate side effects. | Backend bank | deferred |
| AI-017 | code | advanced | Add a timeout and cancellation path to a long-running AI workflow. | Verify partial work, cleanup, and user-visible failure state. | Concurrency bank | deferred |
| AI-018 | explain | intermediate | Explain deployment environments, configuration, secrets, and promotion. | Identify what changes between development and production. | AI role matrix | deferred |
| AI-019 | design | intermediate | Design a container or process boundary for an AI service. | State dependencies, health checks, resource limits, and shutdown. | Deployment | deferred |
| AI-020 | code | intermediate | Add CI checks for an AI service's tests, evaluation set, and configuration validation. | Make failures reproducible and visible in the pipeline. | CI/Tooling | deferred |
| AI-021 | design | intermediate | Design a rollback path for a prompt, model, retrieval, or tool change. | Separate reversible configuration from data or side-effect risk. | Deployment | deferred |
| AI-022 | explain | intermediate | Explain drift, regression, and quality monitoring after deployment. | Define a baseline, alert threshold, and review interval. | MLflow evaluation docs | deferred |
| AI-023 | code | intermediate | Build a small dataset versioning and experiment-record workflow. | Preserve the data, configuration, code, and result relationship. | Data engineering | deferred |
| AI-024 | design | advanced | Explain data retention and redaction for prompts, traces, and evaluation artifacts. | Identify sensitive fields, access boundaries, and deletion behavior. | Security; governance | deferred |
| AI-025 | explain | intermediate | Distinguish a model outage, provider throttling, malformed output, and application failure. | Give distinct logs, retries, and user-facing responses. | Reliability | deferred |
| AI-026 | code | advanced | Build a provider-adapter test suite with timeout, malformed response, and partial failure cases. | Verify the application contract independently of a live provider. | Testing bank | deferred |
| AI-027 | design | advanced | Explain ownership boundaries between model, retrieval, tool, and application code. | Draw dependencies and identify where policy and validation belong. | AI role matrix | deferred |
| AI-028 | code | intermediate | Add a small end-to-end trace across an API request and a tool call. | Preserve correlation across boundaries without leaking sensitive content. | Observability | deferred |
| AI-029 | design | advanced | Design a safe evaluation process when ground truth is incomplete or subjective. | Combine curated examples, human review, and explicit uncertainty. | Local thesis practice | deferred |
| AI-030 | explain | advanced | Explain how a prototype AI feature becomes production software. | Connect contracts, evaluation, security, observability, deployment, and rollback. | Current engineering context | deferred |
