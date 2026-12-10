# AGENTS.md

Personal practice repo. It contains NeetCode submissions, a local reviewer app, the public practice log, and coach-facing practice banks.

## Layout

| Path | What it is |
|---|---|
| `Data Structures & Algorithms/<slug>/submission-<n>.cpp` | Submissions, synced from NeetCode. Never hand-edit synced files. |
| `src/`, `web/`, `resources/`, `CMakeLists.txt` | The reviewer app: Qt6 shell plus a local web UI. |
| `Review sessions/*.json` | Machine record of timed sessions. Source of truth for time and results. |
| `Review sessions/.attempts.json` | Open practice attempts: one file, any number of unfinished attempts. Runtime state, ignored by git. |
| `Review sessions/.server.json` | Runtime state of a running app instance (pid, port, url). Ignored by git. |
| `Review sessions/.active-attempt.json` | The pre-multi-attempt single slot. Read once for migration, then ignored. Ignored by git. |
| `practice/goals.md` | Dated practice targets. Public on purpose. |
| `practice/roadmap.md` | Current stage, readiness gates, review windows, and progression rules. |
| `practice/policy.md` | Learn, Practice, and Mock interview modes, assistance recording, and what counts as an independent attempt. |
| `practice/exercises.json`, `practice/exercises/` | Curated diagnostic, C++ core, blank-file, and Linux modules with ordered variants and trusted judge fixtures; expected answers stay private until a check or reveal. |
| `practice/log.md` | Append-only session journal. Coach writes it on "log things". |
| `practice/review-log.md` | Append-only evidence for spaced reviews and status changes. |
| `practice/cs-bank.md` | Active raw C++/Linux bank with status: `new`, `drilling`, `solid`. |
| `practice/banks/index.md` | Multi-bank catalog entry point and selection policy. |
| `practice/banks/*.md` | Coach-facing banks for algorithms, systems, backend, projects, quant systems, tooling, and opt-in AI/platform practice. |
| `practice/lessons/cpp/C01.md` through `C12.md` plus `index.md` | C++ lesson bank. Maps one lesson to one cs-bank ID, with a stated order and per-lesson code blocks that `scripts/verify_lessons.py` checks. A lesson that holds more than one idea exposes named rungs, and rungs are sub-rows of that bank ID. |
| `scripts/progress.py` | Regenerates `PROGRESS.md` from the session JSONs. |
| `scripts/verify_lessons.py` | Compiles and runs every C++ block in the lesson bank, and diffs real stdout against the documented output. Run it after editing any lesson. |
| `scripts/verify_exercises.py` | Compiles output-prediction examples and safe repair references, checking their real output against the exercise data. |
| `tests/`, `playwright.config.cjs` | Isolated real-server contract checks and browser journeys; no tests write actual practice records or call live models. |
| `PROGRESS.md` | Generated output. Do not edit by hand. |
| `neetcode-150-list.json` | Tracked catalog metadata for all 150 problems. |
| `leetcode_questions.json` | Local-only metadata dump, about 20 MB, ignored by git. Required to run the app. |

## Commands

```sh
cmake -S . -B build && cmake --build build -j 8   # build the reviewer app
open build/NeetCodeReviewer.app                   # run it; the web UI opens in the browser
cmake -S judge -B judge/build && cmake --build judge/build -j 8  # build the judge CLI
./judge/build/judge --selftest                    # run the judge fixtures
python3 scripts/progress.py                       # regenerate PROGRESS.md
python3 scripts/verify_lessons.py                  # compile and run every lesson code block
python3 scripts/verify_exercises.py                # verify diagnostic content and repair fixtures
npm ci && npm test                                # HTTP contracts and Playwright browser journeys
```

## Bank contract

- Read `practice/roadmap.md` before selecting a prompt, then use `practice/review-log.md` to find due reviews.
- Read `practice/banks/index.md` before selecting a non-NeetCode prompt.
- Select one to three prompts per session; catalog size is not a quota.
- Keep raw C++/Linux, algorithms, debugging, and project defense as the default pool.
- Keep `practice/banks/ai-platform.md` opt-in and deferred unless the user asks for it.
- Rows in `practice/banks/*.md` carry an ID, mode, difficulty, prompt, pass condition, source, and status. Active raw-coding rows use a compact ID, prompt, pass condition, and status shape. The legacy three-column rows at the top of `practice/cs-bank.md` remain supported.
- The Qt app runs NeetCode 150 timed tests and, from the v2 workspace, bank attempts too; the coach still selects prompts for coach-run sessions.

## Coaching interaction

- Hint and answer behavior follows `practice/policy.md`: Learn, Practice, and Mock interview modes; assistance is recorded exactly as it happened, guided attempts never count toward the solid rule, and one attempt produces one review-log entry.
- When the user asks to practice, ask learning or practice first, then lanes, suggest one focused set, then lock targets.
- Default to focus-first: one short suggestion plus the lane question, no status recap, no risks, no full catalog.
- Exception: a lesson session opens with an orientation block, roughly one screen of prose, covering where the session sits in the roadmap arc plus the concept's terms and neighborhood, defined in place. Practice machinery gets one clause at the moment a decision needs it, not a glossary. Orientation precedes the status recap and hands back to a concrete prompt in the same breath.
- Treat anything without a passing `practice/review-log.md` entry as unfamiliar, including the practice machinery itself. Walk into it before using it, and never treat a missing entry as a character flaw.
- List available lanes concisely only while choosing targets.
- Keep status, pressure, and roast to one short block unless the user asks for more.

## Lesson contract

- Lessons teach, bank rows test.
- `## Where this sits` is a required section in every lesson: the problem it answers, its position in the arc, a concrete anchor in `norn`, `weir`, or `orda-book`, and one real-world instance. Cite a project file only after reading it.
- Each `practice/lessons/cpp/C*.md` holds: why it matters, theory, one working program per rung with real output, one broken program with a diagnosis, a worked trace, common mistakes, then a five-item quiz.
- A rung is passed on its own evidence, logged with its own rung ID, and tracked independently. A rung with no passing entry is unmeasured.
- A lesson's lowest rung stays deliberately below the language where the concept warrants it, so the entry point is reachable.
- Quizzes reuse due reviews and weak items before new material.
- Log lesson attempts in `practice/review-log.md` with Mode explain unless the pass condition names code or debug. A rung-carrying row also needs a `Rung:` line, and an entry without one is incomplete. A curated row also needs an `Exercise:` line naming the variant; entries written before variant pools existed are exempt and count as the first variant.
- Guided quiz help never counts as independent.
- Fence tag states how a lesson code block must behave, and `scripts/verify_lessons.py` enforces it.

## Invariants

- `PROGRESS.md` is generated. Change the script, not the file.
- Session JSONs are the machine truth. The log adds reasoning, never contradicts the JSON on time or results.
- `leetcode_questions.json` stays untracked. Restore it locally before building.
- Coached sessions follow the `code-practice` skill: roadmap and due-review check, reasoning first, a bounded attempt, evidence-based review, explicit "log things".
- Bank rows are prompts, not answers; pass them only after an independent attempt or repair.
- `practice/review-log.md` is append-only. Do not rewrite old entries to make current status look better.
- Mark a bank row `solid` only when its review history meets the roadmap rule.
- Exercise checks distinguish machine-verified output/code results from explicit explanation self-review.
- Saving and leaving preserves a draft without creating a result. Any number of attempts can be open at once; starting another never replaces, closes, or rewrites an existing one, and the only removal is an explicit `Discard`, which writes no result.
- Assistant requests must not block the HTTP/GUI event loop; cancellation affects only the app's owned process.
- Run executable-code checks only for trusted local practice, not untrusted remote submissions; the judge is not a sandbox.
- UI/backend interface and focused-flow requirements live in `docs/workspace-ux-contract.md`.
- Commit messages: `practice: session <date>` for log entries, conventional prefixes otherwise.
