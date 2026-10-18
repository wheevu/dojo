# Mock interview defense

This bank runs the mock interview lane: defend one submission you wrote at least three days earlier, under interview rules.
The rows are rubric rows, so the prompt is what the interviewer asks and the pass condition is the 0-2 score rule the coach applies.
The session script lives in [`docs/interviewer-prompt.md`](../../docs/interviewer-prompt.md); the mock rules live in [`practice/policy.md`](../policy.md).
Stage 7 wants two mocks at least seven days apart, so each mock defends a different submission ([`practice/roadmap.md`](../roadmap.md)).

| ID | Mode | Difficulty | Prompt | Pass condition | Source | Status |
|---|---|---|---|---|---|---|
| INT-001 | defend | intermediate | Walk through the submitted algorithm: what each step does and where the answer is formed. | Score 2 when the walkthrough matches the submitted code and names the answer-forming step; 1 when one follow-up closes the gap; 0 when the walkthrough contradicts the submission or misses that step. | dojo v2 plan S6 | new |
| INT-002 | defend | intermediate | State the invariant the algorithm holds, the line or operation that restores it, and one input that would break it. | Score 2 when the invariant is stated before use and survives one counterexample attempt; 1 when a follow-up makes it precise; 0 when no invariant is offered or the counterexample breaks it. | dojo v2 plan S6 | new |
| INT-003 | defend | foundation | Give the worst-case time and space complexity of the submitted solution and name the input that produces each. | Score 2 when both bounds match the submitted code and the worst-case input is named; 1 when one bound is wrong and corrected after a follow-up; 0 when a bound contradicts the code. | dojo v2 plan S6 | new |
| INT-004 | defend | advanced | Take the follow-ups on edge cases, memory ownership, failure modes, and the trade-off defense, answering without help and repairing any answer that breaks. | Score 2 when every follow-up lands and each broken answer is repaired in place; 1 when one answer needs a second follow-up to land; 0 when a follow-up ends unanswered or contradicted. | dojo v2 plan S6 | new |
| INT-005 | defend | advanced | Run one full mock: pick a submission written at least three days earlier, then explain, complexity, edge cases, memory ownership, failure modes, and trade-off defense, in that order. | Grade all four dimensions; pass when each is at least 1 and the explanation survives the follow-ups; exactly one dimension at 0 is partial and two or more is fail; log one review-log entry with Mode: defend and add a new INT row for every dimension that scored 0. | dojo v2 plan S6 | new |
