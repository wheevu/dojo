# Review log

Append-only evidence for spaced practice.
[`practice/roadmap.md`](roadmap.md) owns the readiness rules and review windows.
This file records what actually happened.

Use one entry per meaningful attempt at a bank ID or NeetCode slug.
Do not create an entry until there is a real result.

## Review checklist

Before closing an entry, confirm:

- The verdict matches the prompt's pass condition.
- The evidence names the implementation, test, trace, repair, explanation, or measurement used.
- Hint use is explicit, so a guided attempt is not counted as independent.
- A repair counts as independent only when the diagnosis and fix were completed without a revealed answer.
- Any status change follows the roadmap's `solid` rule.
- The next review date follows the roadmap window.

## Entry format

```md
## YYYY-MM-DD - <bank-id-or-neetcode-slug>

- Stage: <stage-number-and-name>
- Rung: <rung-id | n/a>
- Exercise: <variant-id>
- Mode: <explain | code | debug | design | measure | defend>
- Attempt: <independent | guided | repair>
- Result: <pass | partial | fail>
- Hints: <none or exact hints used>
- Evidence: <observable result>
- Status: <before> -> <after>
- Next review: <YYYY-MM-DD | 30-day maintenance>
```

- `Rung:` is required when the bank row declares rungs, such as `C01.1`.
- `Exercise:` is written for every curated exercise and names the variant inside that row's module.
- Entries written before variant pools existed have no `Exercise:` line. Their exercise was the first variant, which keeps the row id, so they still count correctly.
- An entry for a rung-carrying row without a `Rung:` line is incomplete and does not close the attempt.
- Rung status is tracked per rung, so a `solid` `C01.3` never implies a `solid` `C01.1`.

<!-- Entries below this line. -->

## 2026-10-22 - D01

- Stage: 0. Diagnostic
- Rung: C01.1
- Mode: explain
- Attempt: guided
- Result: pass
- Hints: 1 hint (assistant), full answer revealed
- Evidence: outcome pass; Output matches.; notes: twice does not pass by reference, only the value, so any modifications do not carry over to the original object.; answer: 3 5 7 inside 34 7; attempt-id=0e0279ba-e207-4572-89a7-18b70ef98546
- Status: new -> drilling
- Next review: 2026-10-22
<!-- dojo-attempt:0e0279ba-e207-4572-89a7-18b70ef98546 -->

## 2026-10-22 - D01

- Stage: 0. Diagnostic
- Rung: C01.1
- Mode: explain
- Attempt: independent
- Result: pass
- Hints: none
- Evidence: outcome pass; Output matches.; no notes recorded; answer: 3 5 7 inside 34 7; attempt-id=997c8190-f773-4eaa-8306-d60234fac098
- Status: drilling -> drilling
- Next review: 2026-10-25
<!-- dojo-attempt:997c8190-f773-4eaa-8306-d60234fac098 -->
