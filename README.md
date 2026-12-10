# dojo

A personal practice repo: NeetCode submissions, a local timed reviewer app, the public log of coached sessions, and a varied catalog of coach-facing practice banks.

Yes I willingly did this 🫩

<div align="center">
  <img src="img/review-mode.gif" alt="Timed review mode" width="900" />
  <br /><br />
  <img src="img/dashboard.png" alt="Dashboard" width="900" />
  <br /><br />
  <img src="img/timer.png" alt="Timer" width="900" />
  <br /><br />
  <img src="img/session-end.png" alt="Session end" width="900" />
</div>

## What is here

- **Submissions.** Solutions sync automatically from NeetCode into `Data Structures & Algorithms/<slug>/submission-<n>.cpp`.
- **Reviewer app.** A Qt6 shell with a local web UI. Build timed reviews from the solved pool or select problems from the full NeetCode 150 catalog. Today lists unfinished attempts, Library offers bank practice, and the coach answers questions alongside the exercise.
- **Judge.** A small C++ CLI (`judge/`) that compiles a solution with sanitizers and with optimizations, runs it against test files with per-test timeouts, and diffs with tolerance. See [judge/README.md](judge/README.md).
- **Practice system.** Dated targets in [practice/goals.md](practice/goals.md), the readiness map in [practice/roadmap.md](practice/roadmap.md), the hint and answer rules in [practice/policy.md](practice/policy.md), the spaced-review log in [practice/review-log.md](practice/review-log.md), the session journal in [practice/log.md](practice/log.md), the active raw-coding bank in [practice/cs-bank.md](practice/cs-bank.md), the multi-bank index in [practice/banks/index.md](practice/banks/index.md), and [PROGRESS.md](PROGRESS.md) regenerated from the session record.
- **Practice banks.** The catalog includes raw C++/Linux, algorithms, concurrency, debugging, QA, backend/data/Python, project defense, quant systems, tooling, and an opt-in AI/platform bank. Choose prompts in the Library or run a coached session.
- **Coaching.** Sessions run with an agent coach: roadmap and due-review check, reasoning first, a timed or bounded attempt, evidence-based review, then a public log entry. The workflow lives in the `code-practice` skill.

## Run it

```sh
cmake -S . -B build && cmake --build build -j 8
open build/NeetCodeReviewer.app
```

Needs Qt6 and `leetcode_questions.json` (local-only, about 20 MB) in the repo root. The app serves its UI at a local port and opens it in the browser.
Open drafts stay local in `Review sessions/.attempts.json`; the old single-attempt file imports once and stays untouched.

## Practice

Today recommends one exercise and lists everything still unfinished.
Start practice, write your answer, then choose Check answer for feedback.
Output and code exercises use deterministic checks; explanation exercises show a self-review checklist.
Save result records the finished practice.
Save and leave keeps your draft and remaining time without marking it failed.
Any number of attempts can be open at once; starting another pauses the running one and never touches the rest.
An attempt you no longer want can be discarded, which writes no record.
The Library lists the tracked 150 problems, every practice-bank row, and the C++ lessons, with search and filters, and starts practice on any of them.
The theme follows the system by default and can be set to light or dark from the header.

The Coach sits beside the exercise on wide windows and opens from the Coach button on narrow windows.
You can cancel a slow response without losing your answer.
Roadmap shows the suggested path and lets you start any anchor prompt without a stage lock.
Timed review lives in the Library and keeps the NeetCode timer and filters.

The code judge runs programs locally as your user account.
Use it only for trusted practice code; it is not a sandbox for untrusted submissions.

Verification commands and isolated browser checks: [tests/README.md](tests/README.md).

Working on the repo: see [AGENTS.md](AGENTS.md) for layout, commands, and invariants.

## Review maintenance and evidence
Historical status excludes future-dated review and session records. Solid maintenance produces an explicit ISO date 30 days later; old "30-day maintenance" entries remain interpretable relative to their review dates. Due solid maintenance is eligible for the recommendation queue. The status JSON also includes learning_evidence (per-item independent pass/fail/partial and guided counts) and recurring_weaknesses (at least two independent failures/partials). These are historical evidence, not mastery or diagnostic labels; roadmap and assistance policy are unchanged.

Recommendations now inspect every declared rung of current-stage anchors, including unattempted rungs alongside already-solid ones. Bank fallback recommendations also avoid offering generic work for fully solid evidence. The mastery rules are unchanged.
