# dojo v2 plan

The subsequent focused-workspace implementation follows [workspace-ux-contract.md](workspace-ux-contract.md).
That contract supersedes this document's initial layout, synchronous assistant requests, and self-assessment-first exercise flow.

Status: revised 2026-10-17 after adversarial review of the first draft. Build round 1 dispatching.
Owner: Josh.
This file is the build plan for upgrading the dojo reviewer into a trainer that gets opened, answers questions when answers help, and records practice honestly.

## Why

The reviewer app was built in April 2026 and has been used once (PROGRESS.md: 1 session, 12 timed minutes, last session 2026-04-05, streak 0).
The recorded Endava failure was a surface that outran the ability to defend it unaided.
The Amaris and AvePoint processes are live and AvePoint's final assessment lands 2026-11-03.
Dates in this file are motivation and defaults, not acceptance gates.
The v2 product rule came from Josh directly: the assistant should know when to explain or answer, because seeing good code is part of learning it.
So the design records honestly instead of restricting, and ships the workspace first.

## Modes

Three modes exist, and every attempt is tagged with one.
The full text lives in `practice/policy.md`:

- **Learn.** Reading a lesson, dissecting a solution, asking anything.
  Answers and full code are free.
  Learn work never logs a pass.
- **Practice.** An attempt against the timer.
  Conversation with the assistant stays open, because asking "what does this line do" mid-attempt is legitimate learning.
  Two shortcuts sit beside the input: Hint (the coach points at the idea without handing over the solution) and Show answer (full solution revealed).
  Every assistance use is recorded exactly as it happened.
- **Mock interview.** An attempt under interview rules.
  Help arrives only through an explicit "Request help" button, and using it marks the attempt assisted.

Honesty lives in the record, not in restrictions.
The app records what happened and computes statuses and next-review dates from the roadmap windows.
The assistant explains, hints, grades, and answers.
Neither pretends the other did its job.

## Ground rules

- The app writes the attempt record; the assistant never writes it and never computes status or next-review dates.
- One attempt produces one review-log entry, appended by the app when the attempt closes, with a guarded idempotent close.
- Every closed attempt, bank or NeetCode catalog, also writes into the session record using the existing session JSON schema, so streaks and reminders see all practice.
- No mutable badge state; badges derive from records.
- `Review sessions/*.json` remains the machine truth and its schema does not change.
  `PROGRESS.md` stays generated; `leetcode_questions.json` stays untracked; synced submission files stay untouched.
- Unaided checkpoint at every stage transition, per the existing roadmap rule: explain the structures, make one change without generated code, diagnose a failing test, defend a trade-off.

## Verified current state

Facts checked in the repo and live on 2026-10-17, cited so a fresh session does not re-derive them:

- App: Qt6 C++17, single target `NeetCodeReviewer` (`CMakeLists.txt:1-40`).
  Components used: Core, Gui, Widgets, Network.
- `MainWindow` owns `WebBridge` and `WebAppServer`, writes runtime state to `Review sessions/.server.json` with `pid`, `port`, `url`, `startedAt`, and removes it on quit (`src/main_window.cpp:81-102`).
- `WebAppServer` is a hand-rolled HTTP server over `QTcpServer` serving `web/` static files plus JSON endpoints, one request per connection, response then close (`src/web_app_server.h:10-37`, `src/web_app_server.cpp:85-106`).
  There is no streaming support today, so the v2 assistant transport is request and response, not a token stream.
- Existing routes: `GET /api/bootstrap`, `GET /api/history`, `POST /api/generate-test`, `POST /api/save-session`, `POST /api/open-url` (`src/web_app_server.cpp:149-179`).
- `WebBridge::bootstrap()` returns ok/error, questionCount, categories, difficultyCounts, questionLibrary, history, sessionsCount (`src/web_bridge.cpp:69-87`).
  This is the injection point for new payload keys.
- `WebBridge::ensureCatalog()` loads only `neetcode-150-list.json` and `leetcode_questions.json` (`src/web_bridge.cpp:237-293`), so bank rows are invisible to the app today.
- Bank row shapes: `practice/cs-bank.md` uses a compact `ID | Prompt | Pass condition | Status` table and the D01, D01b, D01c rows are ragged with no Status cell (`practice/cs-bank.md:65-73`); `practice/banks/*.md` uses the full `ID | Mode | Difficulty | Prompt | Pass condition | Source | Status` shape (`practice/banks/index.md:36-50`).
- `AppPaths::findRepoRoot()` walks up from the current working directory first, then the app directory, looking for `Data Structures & Algorithms` plus the two catalog JSONs (`src/app_paths.cpp:17-45`).
  Running the binary with a working directory inside a repo copy targets that copy.
- `SessionStore::loadSessions()` and `saveSession()` are the only writers of session JSONs (`src/session_store.h:9-19`).
- Session record schema: `config`, `date` (format `dd-MM-yyyy`), `elapsed_seconds`, `ended_at`, `questions[]` with `result` among "solved clean", "solved messy", "partial", "failed", `session_number`, `started_at` (`src/models.h:38-47`, `src/web_bridge.cpp:364`, `scripts/progress.py:37,120`).
- Streak math lives in `scripts/progress.py:48-65`: unique sorted practice dates, consecutive-day runs, current streak returns 0 when the latest practice day is two or more days old.
- Review-log entry format with `Stage`, `Rung`, `Mode`, `Attempt` (independent/guided/repair), `Result`, `Hints`, `Evidence`, `Status`, `Next review` (`practice/review-log.md:23-35`); the file has no entries yet.
- Roadmap frontmatter carries `current_stage` (`0-diagnostic`); the stage map, solid rule (three independent passes, one delayed, two modes), review windows, and selection priority live in `practice/roadmap.md:34-61,71-85,100-108`.
  Stage 0's level calibration is gated on `C01.1` having a passing entry (`practice/roadmap.md:25-26`).
- opencode is v2.0.32 on this machine.
  `opencode serve --hostname 127.0.0.1 --port 0` works and prints one stdout line with the assigned URL, but this version prints no password line and the API 401s without credentials, so the token source is unresolved.
- `opencode run --format json [--session <id>] [--agent <name>]` exists as a per-prompt subprocess path that needs no token.
  This is the chosen v2.0 assistant transport: one process per prompt, no daemon, no token hunt, no PID lifecycle to get wrong.
  The serve plus HTTP path (which would allow streaming) is a documented upgrade, not v2.0 scope.

## Target state

```
launchd agent ──> notification when no session in 2 days
NeetCodeReviewer.app
  └─ WebAppServer (existing, serves web/ UI)
      ├─ dashboard strip: streak, due reviews, stage        (new, C++ computed)
      ├─ today card: queue top + reason, one-click floor session (new, C++ computed)
      ├─ ring attempt registry: Learn | Practice | Mock, assistance recorded (new, C++)
      ├─ practice views (existing)
      └─ assistant rail ──> /api/assistant/ask ──> opencode run subprocess (per prompt)
judge CLI (new, no Qt): compile sanitized + timed, run tests, diff, verdict JSON
rival race (later wave): judge fuzz mode + free-model workers as blind rivals/oracles
```

One repo, no fork, no new project.
No `opencode serve` daemon is spawned in v2.0, so there is no orphan process problem to manage.

## Frozen API contract (build round 1)

The web UI package and the C++ services package meet exactly here.
Both sides implement this and nothing else; the browser never talks to opencode directly and never receives credentials.

Existing routes keep their shapes.
Additions:

- `GET /api/bootstrap` payload additions:
  - `assistant: {status: "ready"|"error", transport: "opencode-run", directory, error?}` (no url, no credentials)
  - `progress: {currentStreak, longestStreak, lastSessionDate, dueCount, currentStage, stageName}`
  - `queue: {top: {id, bank, title, prompt, passCondition, status, reason}, next: [same shape]}` where title is a truncated prompt and reason names why the row was picked per the roadmap selection priority
- `GET /api/ring/status` → `{ok, attempt: null | {id, bankId, bank, title, prompt, passCondition, mode: "practice"|"mock", startedAt, hintCount, answerRevealed, assisted}}` (restores an in-progress attempt after app restart)
- `POST /api/assistant/ask` `{text, mode: "learn"|"practice"|"mock"}` → `{ok, reply, error?}`
  C++ wraps the text in the mode's fixed template and runs opencode; the reply is the assistant's markdown text.
- `POST /api/ring/start` `{bankId, mode: "practice"|"mock"}` → `{ok, attempt}` (same attempt shape)
- `POST /api/ring/help` `{attemptId, kind: "hint"|"answer"}` → `{ok, attempt, reply}`
  Increments hintCount or sets answerRevealed, sets assisted true, and returns the assistant's reply for a fixed help template.
- `POST /api/ring/close` `{attemptId, outcome: "pass"|"partial"|"fail", notes?}` → `{ok, sessionFile, reviewLogEntry}` or `{ok: false, error: "attempt already closed"}` on repeat
  Close writes both records and clears the active attempt:
  - Session record: `config.mode_name` = "Bank Practice" or "Mock Interview", `preset_name` = bankId, `question_count` = 1, `questions[0]` with `slug` = bankId, `category` = bank name, `difficulty` = row difficulty, `solved` = outcome pass, and `result` mapped into the existing vocabulary: pass with no hints and no reveal → "solved clean", pass otherwise → "solved messy", "partial" → "partial", fail → "failed".
  - Review-log entry: one, in the `practice/review-log.md:23-35` format, with `Attempt:` = independent when the attempt closed with hintCount 0 and no reveal, otherwise guided; `Hints:` listing what was actually consumed; `Status:` and `Next review:` computed from the roadmap windows (`practice/roadmap.md:71-85`).
  - The active attempt persists to `Review sessions/.active-attempt.json` (new gitignored runtime file) on every transition, is cleared on close, and is restored on app start.

## Slice plan

### S0: Hint policy (revised this round)

Status: first version shipped 2026-10-17 as the ladder lockdown; revised to the three-mode model the same day after review.
Files: `practice/policy.md`, `AGENTS.md` (two lines), `README.md` (line updated at integration once the workspace ships).

Acceptance:
1. `practice/policy.md` describes Learn, Practice, and Mock interview with honest recording, and no rule that strips or withholds content mechanically.
2. `AGENTS.md` points at it and matches its model.
3. A coach session can quote the three modes unprompted.

### S1 + S2: The workspace (build round 1, two parallel packages over the frozen contract)

**S1: C++ services.**
Files: `src/assistant_host.h`, `src/assistant_host.cpp`, `src/bank_queue.h`, `src/bank_queue.cpp`, `src/attempt_log.h`, `src/attempt_log.cpp`, `src/progress.h`, `src/progress.cpp` (all new, sources pre-registered in `CMakeLists.txt`), plus `src/web_bridge.h`, `src/web_bridge.cpp`, `src/web_app_server.cpp`, `src/main_window.cpp`.
Must not touch: `web/`, `scripts/`, `judge/`, `practice/`, `docs/`, `src/models.*`, `src/session_store.*`, root `CMakeLists.txt`.

Behavior:
- `AssistantHost`: stateless per-prompt runner.
  `ask(text, mode)` assembles the mode's fixed template around the user text, runs `opencode run --format json [--session <id>] [--agent coach]` with working directory = repo root and a bounded timeout (default 120 s), parses the JSON envelope for reply text and session id, remembers the session id for continuity within the app run, and returns the reply.
  A live round-trip check happens once during the build (one cheap Learn-mode question).
  No long-lived child, no token handling, no process-group work.
- `BankQueue`: reads `practice/cs-bank.md` compact rows (tolerating ragged rows with a missing Status cell) and `practice/banks/*.md` full rows; ranks per the roadmap selection priority (`practice/roadmap.md:100-108`): due failed or partial first, then drilling rows approaching their window, then current stage anchors; deferred rows and `practice/banks/ai-platform.md` stay out.
  The top item's `reason` names the rule that picked it.
- `AttemptLog`: owns review-log parsing and writing.
  Parses entries for due counts, computes `Status` and `Next review` from the roadmap windows, and appends one entry per closed attempt with a closed-guard so a repeat close cannot double-write.
  Session JSON is written first, then the log entry; a log-write failure surfaces an error and marks the entry pending rather than silently vanishing.
- `Progress`: ports the streak math exactly (`scripts/progress.py:48-65`), computes dueCount from `AttemptLog` parsing, and reads `current_stage` from the roadmap frontmatter plus the matching stage name from the stage map.
- New routes per the frozen contract, including `GET /api/ring/status` for reopen.
- Active attempt persistence to `Review sessions/.active-attempt.json` on every transition, cleared on close, restored on start.

Acceptance:
1. `cmake -S . -B build && cmake --build build -j 8` succeeds with the pre-registered sources.
2. Integration checks run against a temp copy of the repo (`cp -R` to the opencode temp dir, then run the built binary with working directory inside the copy, verified by which `.server.json` it writes), so the real records stay untouched.
3. On the copy: `bootstrap.progress` matches `python3 scripts/progress.py` output for the same data (streak 0, longest 1, last session 2026-04-05); `bootstrap.queue.top.id` is the Stage 0 anchor `D01` with a reason line naming the rule.
4. Ring walkthrough on the copy via curl: start `D01` practice, one hint, close partial; exactly one new session JSON dated today with `result` "partial" and `mode_name` "Bank Practice"; exactly one review-log entry appended with `Attempt: guided`, the hint listed, and a `Next review` date inside the roadmap window for a failed or partial attempt; a second close call returns the already-closed error; `dueCount` then reflects the new entry.
5. Reopen: start an attempt, kill the app, restart it, `GET /api/ring/status` returns the same attempt with its hint count.
6. One live assistant round-trip through `POST /api/assistant/ask` in Learn mode returns a non-empty reply.
7. `git diff --stat` shows only owned files; `src/models.*` and `src/session_store.*` diffs are empty.

Verification: the build command in the real repo, the temp-copy walkthrough, `python3 scripts/verify_lessons.py` still passing.
Run as: build session; the worker writes all C++ itself.

**S2: Workspace web UI.**
Files: `web/app.js`, `web/styles.css`, `web/index.html`.
Must not touch: everything else.

Behavior:
- Today card on the setup view: `queue.top` with its reason, a "Start floor session (12m)" button that calls `ring/start` with mode practice and a 12-minute timer, and the next two candidates.
- Ring attempt view: prompt and pass condition, mode badge, and per-mode controls: in Practice, free-text input to the rail plus Hint and Show answer buttons; in Mock, the same buttons behind a "Request help" confirmation that is honest about marking the attempt assisted; Submit with outcome pass/partial/fail and optional notes; Give up closes with outcome fail.
- After close: the computed entry summary (status, next review date) and the session file name.
- Assistant rail: transcript list, input box posting to `/api/assistant/ask` with the current mode, status line from `bootstrap.assistant`.
- Progress strip on the dashboard: current streak, longest streak, last session date, due count, current stage from `bootstrap.progress`.
- Rendering discipline: the existing `escapeHtml` helper wraps every dynamic string; no raw `innerHTML` of assistant or bank text; assistant text renders with fenced code in `<pre>` blocks and prose as text.

Acceptance:
1. `node --check web/app.js` passes.
2. Every fetch targets the frozen contract endpoints; no opencode URL appears in `web/`.
3. `escapeHtml` (or textContent) covers every interpolation of assistant, bank, or record text.
4. The five surfaces exist and reference only contract fields: Today card, ring controls for three modes, rail, progress strip, post-close summary.
5. New copy is plain and specific; no placeholder text.

Verification: `node --check web/app.js` plus grep checks from the repo root.
Run as: build session; live click-through happens at integration.

**Integration checkpoint (lead-run, not a worker):** with the app running against the real repo, open the UI in Chrome, walk one complete Learn-mode flow: Today card renders, rail answers a question, progress strip shows the current data, mode toggles.
Ring writes happen only in the temp copy, never against the real records.

### S3: Reminders (build round 1)

Files: `scripts/reminder/dojo-reminder.sh`, `scripts/reminder/com.wheevu.dojo-reminder.plist`, `scripts/reminder/README.md` (all new).
Must not touch: `src/`, `web/`, `Review sessions/` (read-only), any LaunchAgent other than `com.wheevu.dojo-reminder`.

Behavior:
- launchd user agent runs the script daily at a configurable hour (default 20:00, edit the plist before install) plus `RunAtLoad` so a closed lid coalesces to the next wake.
- Staleness from one date parse: a short inline `python3` program reads the `"date"` field of the newest `Review sessions/*.json` with `strptime(value, "%d-%m-%Y")`, matching `scripts/progress.py:37`, and applies the same rule as `scripts/progress.py:48-65`: no session file or last session two or more days old means stale.
- `DOJO_ROOT` env override (default `$HOME/Projects/main/dojo`) so state cases are testable against a temp fixture without touching real records.
- `--check` prints the computed day count and notifies nothing; `--test` fires the banner regardless of state so the one-time macOS permission grant happens on demand; the normal run notifies only when stale, with a one-day variant ("12 minutes today keeps the streak") and a three-or-more-day variant ("streak is dead; run one floor session").
- Notification carries a sound (`sound name "Submarine"`), because silent banners get swallowed by Focus modes.
- README documents install, unload, and how to change the hour.

Acceptance:
1. `plutil -lint scripts/reminder/com.wheevu.dojo-reminder.plist` passes.
2. `bash scripts/reminder/dojo-reminder.sh --check` prints a day count equal to (today − 2026-04-05) on the real repo, read-only.
3. `bash scripts/reminder/dojo-reminder.sh --test` shows a visible banner with sound after the permission grant.
4. With `DOJO_ROOT` on a temp fixture whose session JSON is dated today, the normal run exits silently; with a fixture dated three days back, it fires the stale variant.
5. `launchctl list` shows `com.wheevu.dojo-reminder` after install, and the README documents unload.

Verification: the five commands.
Run as: build session.
Known risk: notifications from a LaunchAgent may need a one-time permission grant; if `osascript` is suppressed even after granting, the README fallback is an `afplay` chime or evaluating `terminal-notifier`.

### S4: Judge CLI (build round 1, independent)

Files: the whole `judge/` tree (new): `judge/CMakeLists.txt` (must work standalone via `cmake -S judge` and as a subdirectory of the root build), `judge/src/main.cpp`, `judge/src/runner.h`, `judge/src/runner.cpp`, `judge/src/diff.h`, `judge/src/diff.cpp`, `judge/README.md`, and fixtures under `judge/problems/two-sum/`.
Must not touch: `src/`, `web/`, `scripts/`, `practice/`, `docs/`, root `CMakeLists.txt` (the guarded `add_subdirectory(judge)` line is pre-added by the lead).

Design:
- No Qt dependency: C++17, `std::filesystem`, `posix_spawn` for children.
- Contract: `judge run <problem-dir> <solution-file>`; `judge --selftest` runs all shipped fixtures and exits 0 when expected outcomes match.
- Verdict JSON to stdout only; human diagnostics to stderr.
- Problem dir contract: `problem.md` (statement, constraints, I/O format), `tests/NNN.in` + `tests/NNN.out` pairs, `interface.h` (structs and the method signature), optional `harness.cpp` plus a small driver: when present, the judge compiles the harness as one translation unit with `-DSOLUTION_FILE='"<absolute path>"'` so the harness includes the solution file, which then only needs to define the class, exactly like a synced NeetCode submission; when absent, the solution is a full `stdin`/`stdout` program.
- Compile twice per solution: correctness build (`-std=c++17 -fsanitize=address,undefined -g -O1`) and timing build (`-O2`, no sanitizers).
- Per-test wall timeout (default 5 s, flag override); children spawn with `POSIX_SPAWN_SETPGROUP` and a timeout kills the process group with `kill(-pid, SIGKILL)`, so a forking or spinning solution cannot leak processes.
- Output capture bounded per stream with a truncation marker in the verdict; an infinite-print solution is a real failure mode and not a hang.
- Diff tolerance: trim trailing whitespace per line and trailing newlines; otherwise exact line match.
  A per-problem custom checker hook is a documented extension in the judge README, not built in v2.0.
- On sanitizer abort, the report includes the sanitizer's first diagnostic lines.
- Fixtures for two-sum: `problem.md`, `interface.h`, `harness.cpp`, three test pairs, and `solutions/` with: a correct `class Solution` file, an off-by-one file, an infinite-loop file, a use-after-free file, and a brute-force full-program reference (for the later fuzz wave).

Acceptance:
1. `cmake -S judge -B judge/build && cmake --build judge/build -j 8 && ./judge/build/judge --selftest` passes from the repo root, with stdout valid JSON and diagnostics on stderr.
2. The correct `class Solution` file passes through the harness with no stdin parsing written.
3. The off-by-one file fails with the first mismatching line pair shown.
4. The infinite-loop file is killed at the timeout and recorded as timeout, and no orphan process remains (`pgrep` on the fixture binary name).
5. The use-after-free file surfaces an AddressSanitizer diagnostic in the report.
6. At integration, the judge also runs one real synced submission from `Data Structures & Algorithms/` through a temp problem dir and passes, proving the harness against the real file shape.

Verification: the selftest command; the real-submission check happens at integration.
Run as: build session; the worker writes the runner and diff; the fleet may generate test pairs and the README.
Closest existing example: `scripts/verify_lessons.py`, which already does compile-run-compare for lesson blocks.
Stop and report if: Apple clang sanitizer behavior on the fixtures is unusable, or the harness cannot compile a representative `class Solution` file; report the exact compiler error instead of weakening the fixture.

### S5: Rival race loop (later wave)

Goal: free-model workers implement the same prompt blind; the judge races the outputs; mismatches become lessons and hidden-test oracles.
Files: `judge/src/fuzz.h`, `judge/src/fuzz.cpp`, `docs/rival-race.md`.
Design as before: deterministic seeded generator from rules declared in `problem.md`, both binaries under the S4 harness contract, first mismatch written as a minimal case under `failures/`, the brute-force reference doubling as the test oracle.
Run as: coach session plus orchestrate-free workers.

### S6: Mock interviewer lane

Content now (build round 1): `practice/banks/interview.md` (rubric rows in the full bank shape, dimensions scored 0-2: explanation correctness, invariant clarity, complexity accuracy, recovery under follow-up) and `docs/interviewer-prompt.md` (coach template: pick a submission at least three days old, run explain/complexity/edges/memory/failure/trade-off, grade with the rubric, log one review-log entry with `Mode: defend`, and turn weak dimensions into new bank rows).
Panel lane later, after S1/S2 land.
`practice/banks/index.md` is not edited by this slice; the index line is added by the lead at integration after review.
Recommended cadence, not a gate: mock 1 by 2026-10-24, mock 2 by 2026-10-31, before the AvePoint assessment on 2026-11-03.

### S7: Achievements (later wave, small)

Derive-only badges from session and review-log data: first clean solve per category, first 3-day and 7-day streak, first `solid` row, first delayed-review solid, first mock completed, first rival divergence caught.
Definitions as data in `practice/badges.md`; no mutable state.

### S8: UI polish

Open item pending Josh's specifics: which surfaces feel bad (layout, density, typography, timer-to-results flow).
S1/S2 establish the baseline layout; polish is scheduled once the complaint is named.

## Sequencing

| Wave | Work | Packages |
|---|---|---|
| 1 (now) | S1 C++ services, S2 web UI (frozen contract between them), S3 reminders, S4 judge, S6 content | 5 parallel, file-disjoint |
| 2 | S7 badges, S6 panel lane, S5 rival race | after wave 1 lands |
| open | S8 polish | after Josh names the pain |

## Open questions

1. opencode serve token source: deferred; `opencode run` is the v2.0 transport and serve plus HTTP (streaming) is the upgrade path.
2. `opencode run --format json` output shape and session-id field: verified live during the S1 build; if session continuation proves unusable, each ask stands alone and the brief says so.
3. osascript notification permission from a LaunchAgent: one-time manual grant expected; fallback documented in S3.
4. Where the re-typed reproduction diff lands: S4 gives the judge; until then the entry records "re-diff pending" and the rail shows both files side by side.
5. Josh's UI polish specifics: gates S8.
6. Whether coached reasoning for an app-run attempt also belongs in `practice/log.md`: default no, `log.md` stays for coach-run sessions.

## Verification entrypoints

- App: `cmake -S . -B build && cmake --build build -j 8`, then run the bundle.
- Judge: `cmake -S judge -B judge/build && cmake --build judge/build -j 8 && ./judge/build/judge --selftest`.
- Progress cross-check: `python3 scripts/progress.py` compared with the dashboard strip.
- Lessons: `python3 scripts/verify_lessons.py` after any lesson edit (unchanged rule).
- Reminders: the five acceptance commands in S3.
- Integration checkpoint: the Learn-mode walkthrough in S1/S2, lead-run.

## What does not change

- One repo; no fork, no second trainer project.
- `Review sessions/*.json` schema; `PROGRESS.md` stays generated; `leetcode_questions.json` stays untracked and local-only.
- Synced NeetCode submission files stay untouched.
- `practice/review-log.md` stays append-only; machine-tagged entries append at attempt close and never rewrite history.
- The notifications plugin stays removed; reminders are OS-native launchd, not a rebuilt plugin.
- No `opencode serve` daemon in v2.0; nothing in the build holds credentials in the browser.
