---
status: active
current_stage: 0-diagnostic
last_reviewed: 2026-09-29
next_review: after the first diagnostic
---

# Readiness roadmap

This file is the progression and review map for dojo.
The banks are a reference pool. This file decides which small set of prompts matters now and when a stage can advance.

A stage is ready when its evidence gate is met.
Catalog size is not a quota, and a full bank does not need to be completed before moving on.

## Current position

- **Current stage:** 0. Diagnostic
- **Current activity:** baseline
- **Last roadmap review:** 2026-09-25
- **Next roadmap review:** set after the first diagnostic
- **Review history:** `practice/review-log.md`
- **Session journal:** `practice/log.md`

- **Level calibration:** stage 0's gate is not evaluated until `C01.1` has a passing entry.
A gate measured on material above the entry rung measures nothing about the person taking it.

The first session should run D01-D05 or a small equivalent diagnostic.
D01, D01b, and D01c split what used to be one row, because a bundled row cannot tell you which measurement failed.
Do not invent readiness results before real attempts exist.

## Stage map

| Stage | Name | Anchor material | Ready gate | Default status |
|---:|---|---|---|---|
| 0 | Diagnostic | D01-D05 | One honest baseline across C++, Linux, DSA, debugging, and project defense | Current |
| 1 | C++17 core | C01-C12, P01-P06 | Ten core or bridge prompts meet the `solid` rule, spanning at least two modes, including one blank-file repair | Next |
| 2 | Linux and systems | L01-L09 | Seven prompts solid, one failure-path trace, and one repair or runtime probe | Locked |
| 3 | Algorithms and implementation | NeetCode 150, ALG-001 through ALG-040 | Three mixed timed sessions, two clean solves, and one transfer explanation | Locked |
| 4 | Debugging and testing | DBG-001 through DBG-030 | Three evidence-producing repairs, one regression test, and one tool-choice explanation | Locked |
| 5 | Concurrency and performance | CON-001 through CON-025 | Correctness before optimization, one measured result, and one bottleneck explanation | Locked |
| 6 | Project ownership | PRJ-001 through PRJ-020 | Two project defenses, one live modification, and one failure or test-limit explanation | Locked |
| 7 | Interview simulation | Mixed active banks | Two mock sessions at least seven days apart with no major hints | Locked |
| 8 | Secondary breadth | BE-001 through BE-025, QNT-001 through QNT-015 | Chosen for a target role or project, not required for the default path | Optional |
| 9 | AI/platform | AI-001 through AI-030 | Explicitly requested and tied to a real project or role | Deferred |

## Review status

A bank row and a stage have different statuses.

### Row status

- `new`: no meaningful independent attempt yet.
- `drilling`: attempted, but the result needs another pass or still relies on hints.
- `solid`: three successful independent reviews and at least one delayed review.
- `deferred`: intentionally outside the active route.

A failed independent review after `solid` returns the row to `drilling`.
The next independent pass starts a new three-pass sequence.
A guided attempt does not count as an independent review.
A delayed review happens at least seven days after the previous pass.
A row's prompt fixes its mode, so mode diversity is checked at the stage gate instead of inside one row.

### Stage outcome

- **Advance:** every stage gate is met and the stage checkpoint is clean.
- **Repeat:** one or more anchors are still partial, shaky, or overdue.
- **Regress:** two consecutive failed checkpoints, or the same core failure appears three times.

Repeat one stage, not the whole catalog.

## Review windows

Review windows are flexible. They prevent a successful first attempt from being mistaken for durable skill.

| Event | Next review |
|---|---|
| Failed or partial attempt | Next practical session, then 48-72 hours if still weak |
| First independent pass | 2-3 days later |
| Second independent pass | About 7 days later |
| Third independent pass | 14-21 days later |
| Solid maintenance | About every 30 days |
| Before a mock or interview | Within 7 days |

A session is one to three prompts.
A floor session can be one recall, one repair, or one short explanation when a full coding block does not fit the day.

## Stage checkpoints

Run a checkpoint every 8-12 sessions or every 14 days, whichever comes first.

A checkpoint contains:

1. One code prompt.
2. One explanation or design prompt.
3. One debugging, measurement, or project-defense prompt.

Use the checkpoint to decide `advance`, `repeat`, or `regress`.
Do not use a calendar date alone to force advancement.

## Selection priority

When choosing a session, use this order:

1. Failed and partial items whose next review is due.
2. Drilling items approaching their spaced-review window.
3. The current stage's anchor prompts.
4. One variety prompt from a neighboring bank.
5. A new prompt only when the redo queue is clear.

The AI/platform bank stays out of automatic selection.
Finance theory and trading research stay outside the current systems-entry route.

## Stage details

### Stage 0: Diagnostic

Run D01-D05 once, preferably in separate short sessions if needed.
D01 covers rung `C01.1`, D01b covers `C01.2`, and D01c covers `C01.3`.
Run them in that order, because each rung assumes the one before it.

Record for each item:

- Result.
- Hints used.
- Missing concept.
- Confidence before seeing an answer.
- Next review date.

The diagnostic creates the first redo queue. It does not create a permanent weakness label.

Level calibration is the gate's first step, not a warm-up.
Do not score the diagnostic above rung `C01.1` and record a miss as a weakness, because that would measure the rung rather than the person.

### Stage 1: C++17 core

Prioritize C01-C12 and P01-P06.
Count a lesson with rungs once per rung passed, not once per lesson read.

The gate is based on independent behavior, not reading.
A prompt can become solid through a blank-file implementation, a repair, or a follow-up explanation, as long as the pass condition is real.

### Stage 2: Linux and systems

Prioritize L01-L09.

Keep runtime-dependent work honest.
On macOS, explanation and trace evidence count, but mark actual Linux execution as deferred.

### Stage 3: Algorithms and implementation

Use the NeetCode 150 for problem coverage and ALG prompts for reasoning, variants, proofs, and tests.

Do not require all 150 problems to be solid before using the catalog for interviews or systems work.

### Stage 4: Debugging and testing

Prioritize DBG-001 through DBG-030.

A debugging prompt is complete only when the evidence narrows the cause and the repair or test is verified.

### Stage 5: Concurrency and performance

Prioritize CON-001 through CON-025 after correctness is stable.

Every performance prompt needs a workload, measurement, and limitation.

### Stage 6: Project ownership

Prioritize PRJ-001 through PRJ-020.

A project defense is complete only when it includes an invariant, a failure boundary, test limits, and a live ownership check.

### Stage 7: Interview simulation

Run two mock sessions at least seven days apart.

A mock includes timed reasoning, code, debugging, and project explanation. Record which stage supplied the weakness.

### Stage 8 and 9: Optional breadth

Choose backend, data, Python, quant systems, or AI/platform only when a target role or real project makes that lane useful.

These stages do not block raw-coding readiness unless explicitly selected as the current target.

## Change log

| Date | Change | Reason |
|---|---|---|
| 2026-09-25 | Created roadmap and readiness gates | Catalog needed progression and review rules, not more prompts alone |
| 2026-09-29 | Added the rung model, split D01 into three rows, and gated stage 0 on `C01.1` | C01 opened on move semantics and a subobject lifetime question, so the entry rung was set above where practice actually starts |
