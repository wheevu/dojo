# Mock interviewer script

Status: coach script for the mock interview bank, written 2026-10-17 with build round 1 (dojo v2 plan S6).
Rubric rows: [`practice/banks/interview.md`](../practice/banks/interview.md).
Mock rules: [`practice/policy.md`](../practice/policy.md).
Entry format: [`practice/review-log.md`](../practice/review-log.md).
One mock per session. Stage 7 wants two mocks at least seven days apart, each with no major hints ([`practice/roadmap.md`](../practice/roadmap.md)).

## Pick the submission

- Source: one file from `Data Structures & Algorithms/<slug>/submission-*.cpp`, or a row from `practice/banks/*.md` whose review-log entry is at least three days old.
- Age: the newest submission for that slug must be at least three days old. Check it with:

  ```sh
  stat -f '%Sm %N' -t '%Y-%m-%d' "Data Structures & Algorithms/<slug>"/*.cpp
  ```

- Do not defend a file written today, and do not reuse the slug from the previous mock.
- Read the submission yourself before the first question; the candidate answers the first two questions from memory, then you open the file together for the rest. The three-day rule exists so recall is tested instead of recognition.

## Run the questions, in this order

1. Explain. Open with: "Walk me through the algorithm you submitted: what each step does, and where the answer is formed." If no invariant appears, press once: "What stays true before and after each iteration?"
2. Complexity. "Worst-case time and space, and the input that produces each."
3. Edge cases. Open the file, then: "Empty input, one element, duplicates, extreme values: which of these does your code handle, and which does it not? Point at the line."
4. Memory ownership. "Who owns each container or allocation here? What is copied, what is referenced, and how long does each live?"
5. Failure modes. "Name an input or environment where this code is wrong, and what the failure looks like when it hits."
6. Trade-off defense. "Change one design decision here. What does the change cost, and what would make you reverse it?"

## Press follow-ups without giving answers

- Stay on their own code: "which line", "why that bound", "what breaks that", "how would you know", "state it as a rule", "what would you test first".
- Never name the missing case, the correct bound, the fix, or the library call that solves it.
- At most two follow-ups per question. If the second does not land, stop, score the dimension, and move to the next question.
- A stall gets a narrower question, not an answer. Only a request for help gets an answer.

## Mock rules

From [`practice/policy.md`](../practice/policy.md):

- Help arrives only when the candidate asks for it: "request help" is the button. A pause, a wrong answer, silence, or a follow-up is not a request.
- Hold explanations and answers until asked. When asked, answer fully, then record the exact request and mark the attempt assisted.
- A mock with no help requested is an independent pass. Help at one question does not end the mock; it sets `Attempt: guided` in the entry.
- In the app, "Request help" in the mock view is the only door, and using it marks the attempt assisted. Do not open it for anything less.

## Grade the rubric

Fill this table while the mock runs, one score per dimension:

| Dimension | Row | Score (0-2) | What moved it |
|---|---|---|---|
| Explanation correctness | INT-001 | | |
| Invariant clarity | INT-002 | | |
| Complexity accuracy | INT-003 | | |
| Recovery under follow-up | INT-004 | | |

The 0-2 anchors are the pass conditions on those rows. The close is:

- pass: every dimension is at least 1 and the overall explanation survived the follow-ups.
- partial: exactly one dimension scores 0.
- fail: two or more dimensions score 0.

Result comes from those scores; Attempt comes from the help record: `independent` when nothing was requested, `guided` when help was requested.

## Write the entry

Append one entry to [`practice/review-log.md`](../practice/review-log.md), in the file's existing shape and with no extra fields:

```md
## YYYY-MM-DD - <slug>

- Stage: 7-Interview simulation
- Rung: n/a
- Mode: defend
- Attempt: <independent | guided>
- Result: <pass | partial | fail>
- Hints: <none or the exact help requests>
- Evidence: <rubric scores>; <submission path>; <stage that supplied the weakness>
- Status: <before> -> <after>
- Next review: <YYYY-MM-DD | 30-day maintenance>
```

- Stage is the mock's home stage. When the roadmap is still on an earlier stage, name the stage that supplied the weakness in Evidence instead of changing the stage map.
- A mock explains a submitted solution, so Attempt is `independent` or `guided`; `repair` belongs to debugging attempts.
- Hints is `none` for an unassisted mock, otherwise the exact requests and what was answered.
- Evidence leads with the four rubric scores, because that is what the coach graded.
- Status follows the roadmap row rule: a first real attempt moves `new -> drilling`, and `solid` waits for three independent passes, one of them delayed, across two modes.
- Next review follows the roadmap windows: first independent pass 2-3 days later, a guided pass or a partial result at the next practical session, a failed or partial retry 48-72 hours later if still weak.

Filled example, dates illustrative:

```md
## 2026-10-24 - two-integer-sum

- Stage: 7-Interview simulation
- Rung: n/a
- Mode: defend
- Attempt: independent
- Result: pass
- Hints: none
- Evidence: rubric INT-001 2, INT-002 2, INT-003 2, INT-004 1; defended `Data Structures & Algorithms/two-integer-sum/submission-3.cpp`; bounds correct on the first pass, duplicate-key edge case needed a second follow-up before the code path was named; weakness supplied by stage 1 (C++17 core)
- Status: new -> drilling
- Next review: 2026-10-27
```

## Close out

- Add a new row to `practice/banks/interview.md` for every dimension that scored 0: next free INT id, same shape, prompt and pass condition aimed at that gap.
- Book the next mock at least seven days after this one, and only after this entry exists. The plan's cadence, not a gate: mock 1 by 2026-10-24, mock 2 by 2026-10-31, ahead of the AvePoint final assessment on 2026-11-03.
- When the app runs the mock, it writes the session record and the review-log entry at close. In that case do not append a second entry; the coach supplies the notes only.
