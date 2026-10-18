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
- Mode: <explain | code | debug | design | measure | defend>
- Attempt: <independent | guided | repair>
- Result: <pass | partial | fail>
- Hints: <none or exact hints used>
- Evidence: <observable result>
- Status: <before> -> <after>
- Next review: <YYYY-MM-DD | 30-day maintenance>
```

- `Rung:` is required when the bank row declares rungs, such as `C01.1`.
- An entry for a rung-carrying row without a `Rung:` line is incomplete and does not close the attempt.
- Rung status is tracked per rung, so a `solid` `C01.3` never implies a `solid` `C01.1`.

<!-- Entries below this line. -->
