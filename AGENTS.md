# AGENTS.md

Personal practice repo. Three things live here: NeetCode submissions synced automatically,
a local reviewer app that runs timed sessions, and the public practice log.

## Layout

| Path | What it is |
|---|---|
| `Data Structures & Algorithms/<slug>/submission-<n>.cpp` | Submissions, synced from NeetCode. Never hand-edit synced files. |
| `src/`, `web/`, `resources/`, `CMakeLists.txt` | The reviewer app: Qt6 shell plus a local web UI. |
| `Review sessions/*.json` | Machine record of timed sessions. Source of truth for time and results. |
| `Review sessions/.server.json` | Runtime state of a running app instance (pid, port, url). Ignored by git. |
| `practice/goals.md` | Dated practice targets. Public on purpose. |
| `practice/log.md` | Append-only session journal. Coach writes it on "log things". |
| `practice/cs-bank.md` | CS drill catalog with status: `new`, `drilling`, `solid`. |
| `scripts/progress.py` | Regenerates `PROGRESS.md` from the session JSONs. |
| `PROGRESS.md` | Generated output. Do not edit by hand. |
| `neetcode-150-list.json` | Tracked catalog metadata for all 150 problems. |
| `leetcode_questions.json` | Local-only metadata dump, about 20 MB, ignored by git. Required to run the app. |

## Commands

```sh
cmake -S . -B build && cmake --build build -j 8   # build the reviewer app
open build/NeetCodeReviewer.app                   # run it; the web UI opens in the browser
python3 scripts/progress.py                       # regenerate PROGRESS.md
```

## Invariants

- `PROGRESS.md` is generated. Change the script, not the file.
- Session JSONs are the machine truth. The log adds reasoning, never contradicts the JSON on time or results.
- `leetcode_questions.json` stays untracked. Restore it locally before building.
- Coached sessions follow the `code-practice` skill: status check with pressure, reasoning first, timed session, git review, explicit "log things".
- Commit messages: `practice: session <date>` for log entries, conventional prefixes otherwise.
