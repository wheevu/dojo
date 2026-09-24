# dojo

A personal practice repo: NeetCode submissions, a local timed reviewer app, and the public log of coached sessions.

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
- **Reviewer app.** A Qt6 shell with a local web UI. It builds timed tests from the NeetCode 150 catalog, solved or not, with presets, custom timers, and a session record in `Review sessions/`.
- **Practice system.** Dated targets in [practice/goals.md](practice/goals.md), the session journal in [practice/log.md](practice/log.md), a CS drill bank in [practice/cs-bank.md](practice/cs-bank.md), and [PROGRESS.md](PROGRESS.md) regenerated from the session record.
- **Coaching.** Sessions run with an agent coach: status check, reasoning first, timed solve, code review from the git log, then a public log entry. The workflow lives in the `code-practice` skill.

## Run it

```sh
cmake -S . -B build && cmake --build build -j 8
open build/NeetCodeReviewer.app
```

Needs Qt6 and `leetcode_questions.json` (local-only, about 20 MB) in the repo root. The app serves its UI at a local port and opens it in the browser.

Working on the repo: see [AGENTS.md](AGENTS.md) for layout, commands, and invariants.
