# Workspace refinement 2: open practice, library, path, and themes

Status: implemented; completion review pending.
Date: 2026-10-18.
Authority: this document refines the presentation and attempt-lifecycle rules of
[Focused workspace](workspace-ux-contract.md) and [Workspace UX refinement](workspace-ux-refinement-spec.md).
Where this document and those two disagree, this one wins.
It does not change grading tolerance, assistance semantics, review windows, or the `solid` rule.

Use these words consistently:

- **Must** marks a completion requirement.
- **Should** marks a preferred design choice that may change when layout or usability evidence supports a better one.
- **Out of scope** marks work that needs a separate decision.

## 1. Why

Three problems, all observed in the running app on 2026-10-18:

1. One open attempt blocks everything. `POST /api/ring/start` refuses with `An attempt is already open. Save and leave or close it first.`, and Today renders a single card with `Resume practice`. A paused diagnostic with the timer spent hides the rest of the app. The record becomes a toll gate on the activity.
2. The visible library is 18 problems. The tracked 150-problem catalog, the 238 bank rows, and the 12 lessons never reach the screen. `Custom review` is the only browsing surface, and it can only pool from problems that already have a submission in the repo.
3. Roadmap reads as a flat list. Six rows say `Locked`, nothing is actionable, and the current stage card is not even the same width as the rows under it.

## 2. Decisions

- **Unlimited open attempts.** Any number of attempts can exist. Starting one never fails and never touches another. Two rules survive because they are real: one clock runs at a time, and one check or coach job runs at a time.
- **The library is the catalog.** One destination shows the problems, the bank rows, and the lessons, with search and filters, and every row can start practice.
- **The roadmap is a path.** A visual spine with the current stage expanded and every anchor row startable.
- **Themes.** Light and dark, following the OS by default, with a header toggle.

## 3. Attempt model and storage

### 3.1 File

Open attempts live in `Review sessions/.attempts.json`:

```json
{ "version": 1, "attempts": [ { "id": "…", "bankId": "D01", "…": "…" } ] }
```

Each entry keeps the current `RingAttempt` JSON shape exactly as `RingAttempt::toJson` writes it today.
Add one field: `"updatedAt"` (ISO 8601 local time), rewritten on every persist.
Add `Review sessions/.attempts.json` to `.gitignore` next to the existing `.active-attempt.json` line.

Attempt states, unchanged in meaning:

- **open**: `closedOutcome` is empty and `closingOutcome` is empty.
- **closing**: `closingOutcome` is set; a result is frozen but its writes may not be finished.
- **closed**: `closedOutcome` is set; the attempt is removed from the file after its session and log writes complete.

### 3.2 Migration

On load, in order:

1. If `.attempts.json` exists, parse it. Ignore `.active-attempt.json` completely.
2. Otherwise, if `.active-attempt.json` exists and parses, import it as the single entry, write `.attempts.json`, and leave the old file untouched.
3. An unreadable or malformed `.attempts.json` must not silently become an empty list. Keep the file, refuse to start new work, and report the error through `GET /api/ring/status` as `{ok: false, error}`. Losing the file is worse than refusing to write it.

### 3.3 Clock rule

At most one attempt runs its clock.

- `ring/start` and any save with `paused: false` settle and pause every other running attempt first.
- Starting server boot: every loaded attempt is paused, and the focused attempt is the most recently updated one.
- `settleClock` operates on the running attempt only and persists that attempt.

### 3.4 Focus

The focused attempt is the running one if any, otherwise the most recently updated open attempt.
`ring/status` reports it as `attempt` (shape unchanged, so older clients keep working) and reports the whole set as `attempts`.

## 4. HTTP contract

All existing response fields stay.
New fields are additive and optional on the wire; a missing field degrades to today's rendering, never to `false`.

### 4.1 `POST /api/ring/start`

Body `{bankId, mode, durationSeconds?}`.

- If an open attempt already exists with the same `bankId` and `mode`, return that attempt with `reused: true` instead of creating a second one. This is the double-click guard.
- Otherwise create a new attempt, settle and pause any other running attempt, and return `{ok: true, attempt, pausedAttemptIds: []}` where `pausedAttemptIds` lists the ids this start paused (empty when none). The UI uses it to name what it paused; an empty list falls back to a neutral confirmation.
- The `An attempt is already open` refusal is deleted. No request may fail merely because another attempt exists.
- Unknown bank row, bad mode, and unreadable attempt storage keep their current errors.

### 4.2 `GET /api/ring/status`

```json
{
  "ok": true,
  "attempt": { "…": "the focused attempt, or null" },
  "attempts": [ { "…": "attempt fields", "running": false, "closing": false } ]
}
```

`attempts` is newest first, includes closing attempts, and every element is the same shape as `attempt` plus `running` and `closing`, so the client can open a non-focused attempt without a second fetch.
Every response that already carries `attempt` (save, check, help, job) keeps it; `close` keeps its current response, which has never carried `attempt`.
Job responses add `attemptId` so a late reply can be attributed after a switch.

### 4.3 `POST /api/ring/save`

Body `{attemptId, answer?, notes?, coachDraft?, paused?}`. Per attempt, as today.
Saving with `paused: false` pauses any other running attempt.
Saving one attempt must never modify another.

### 4.4 `POST /api/ring/check` and `POST /api/ring/help`

Require an open attempt matching `attemptId`.
The job slot stays global: while a check or coach job runs, another request returns `{ok: false, error: "assistant is busy"}` and both attempts stay untouched.
A verdict is applied only to the attempt and answer revision it was computed from; the existing `attemptId` + `checkedAnswer` guard stays and now compares against the named attempt.

### 4.5 `POST /api/ring/close`

Body `{attemptId, outcome}`. Unchanged per attempt: one session record, one review-log entry, the existing refuse-when-unverified rule, the existing recovery path while `closingOutcome` is set.

### 4.6 `POST /api/ring/discard` (new)

Body `{attemptId}`.

- Removes an open attempt from the store. Response `{ok: true, discardedId}`.
- Writes **nothing** else: no session file, no review-log entry, no status change, no queue effect.
- Refuses when the attempt is closing (`Finish saving this result before discarding it.`), when the id is unknown (`there is no open attempt with that id`), or when attempt storage cannot be written.
- The route is registered in `web_app_server.cpp` with the same Host, Origin, and content-type guards as every other API route.

## 5. Library data

`GET /api/bootstrap` gains:

```json
"library": {
  "ok": true,
  "lessonsError": "",
  "problems": [ { "slug": "…", "title": "…", "category": "…", "difficulty": "…",
                  "solved": true, "submissionCount": 4,
                  "neetcodeUrl": "…", "leetcodeUrl": "…" } ],
  "banks":    [ { "id": "D01", "bank": "Diagnostic", "bankFile": "cs-bank",
                  "mode": "explain", "difficulty": "…", "prompt": "…",
                  "passCondition": "…", "status": "new", "deferred": false,
                  "title": "One object, several names", "variantCount": 5,
                  "exerciseKind": "output" } ],
  "lessons":  [ { "id": "C01", "title": "Lifetime and value versus reference",
                  "order": 1, "bankId": "C01",
                  "rungs": [ { "id": "C01.1", "title": "one object, several names" } ] } ],
  "counts":   { "problems": 150, "solved": 18, "banks": 238, "lessons": 12 }
}
```

Rules:

- `problems` is the existing `m_fullCatalog` (the tracked 150), including unsolved ones.
  Never send `leetcode_questions.json`; it is about 20 MB and local-only.
- `banks` is every parsed row from `practice/cs-bank.md` and `practice/banks/*.md`, including `practice/banks/ai-platform.md`, which today is skipped at parse time.
  `deferred: true` marks the AI/platform bank and any row whose status is `deferred`.
  `BankQueue::rank()` must skip `deferred` rows, so the AI bank stays out of automatic selection while remaining visible in the library.
- `exerciseKind` is the module's curated `answerKind` (`output`, `code`, `explain`) when `practice/exercises.json` has a module for that id, otherwise `""`.
  `variantCount` is that module's number of variants, or 0 when the row has no curated module.
  A curated row's `title` is the module title.
- `lessons` parses `practice/lessons/cpp/index.md`'s ordered list.
  A lesson's `title` is the ordered-list entry's text; its `order` is that list's position.
  Rung ids come from the backticked ids in each list entry; a rung title is filled from the matching `## Rung C01.1: <title>` heading in the lesson file when present, otherwise `title` is empty and the UI renders the id alone.
  A parse failure sets `lessonsError` and returns `lessons: []`. It never fails bootstrap.
- Caps: problems 200, banks 400, lessons 40. Anything dropped by a cap is reported in `counts`.
- The isolated test fixture reseeds the problem catalog: `tests/support/workspace_fixture.py` gains a deterministic 150-problem metadata seed (synthetic slugs, with `Two Sum` in the seeded set under its real slug and URLs so the solved-problem linkage and the existing journeys stay green; ordering is not load-bearing since the payload sorts by title). Remaining solved-only fields (`categories`, `questionLibrary`, `questionCount`, `difficultyCounts`) stay driven by the repo scan, so unchanged tests stay unchanged.
- The `counts` example above describes the real repository. After the fixture reseed, `counts.problems` is 150 in both the fixture and the real repo, which is what OP-09 asserts in each environment.
- The legacy `categories`, `questionLibrary`, `questionCount`, and `difficultyCounts` fields stay for compatibility.

Each `roadmap[]` item also gains:

```json
"anchorRows": [ { "id": "C01", "title": "…", "status": "new", "mode": "explain",
                  "difficulty": "foundation", "deferred": false } ]
```

Resolved from the anchor cell by expanding row-shaped anchors (`D01-D05`, `C01-C12`, `P01-P06`, `ALG-001 through ALG-040`, and the same forms in later stages) and looking each id up in the bank rows.
Non-row anchors such as `NeetCode 150` and `Mixed active banks` produce an empty array.
Unknown ids inside a range are skipped.
Cap 60 rows per stage.

## 6. Screens

### 6.1 Navigation

Destinations: `Today`, `Library`, `Roadmap`, `History`, and `Coach` on the trailing edge.
The `Custom review` destination is gone; its timed-review flow becomes a tab inside `Library`.

### 6.2 Today

Choose the primary state in this order: incomplete result save, focused attempt, unfinished attempts without a focused one, unfinished timed review, recommendation, empty, loading, failed.

- **In progress** section (`#today-attempts`): one row per open attempt, newest first.
  Each row shows the title, kind, remaining time or elapsed time, and draft state, and offers `Resume practice` plus `Discard`.
  Exactly one visible `button--primary` per view: the focused attempt's resume button is primary; the recommendation's start button becomes secondary while a focused attempt exists.
- The recommendation card renders whenever a queue item exists, in every state except loading and failed.
  Its alternatives disclosure renders with it; the old rule that hid alternatives while an attempt was open is deleted.
  Add one `Browse the library` action next to the alternatives.
- Starting another exercise never asks permission. When another attempt was running, show a quiet confirmation naming the paused attempt from the start response's `pausedAttemptIds` (for example `D02 paused. Your draft is kept.`), falling back to `Another attempt was paused. Your draft is kept.` when the list is empty. An error toast is never the right answer here.
- `Discard` uses an inline confirmation: `Discard this attempt? No record is written.` with `Discard` and `Keep it`.
  Confirming never records a pass or a failure.
- Unfinished timed review keeps its existing precedence and copy, unchanged.

### 6.3 Library

One view, four tabs: `Problems`, `Banks`, `Lessons`, `Timed review`.

- Toolbar: `#library-search` (search), `#library-bank`, `#library-difficulty`, `#library-status` filters, and `#library-count` (`aria-live="polite"`).
- Search matches case-insensitively across title, id, prompt, bank, and category, and is scoped to the active tab.
- `Problems`: title, category, difficulty, solved state, submission count, `Add to review`, and `Open on NeetCode`.
- `Banks`: id, bank, mode, difficulty, prompt excerpt, status chip, `Start practice`, `Mock`.
- `Lessons`: order, id, title, rungs, status chip from the matching bank row, `Start practice`.
- `Timed review`: the existing timer, difficulty, count, category chips, and preset controls, plus `#review-selected` listing the problems chosen from the Problems tab and a `Clear` action.
  Starting with a selection sends those slugs and keeps the server's existing slug-path behavior (`Coached` mode name, mixed difficulty, question count equal to the selection size), so with a selection present the difficulty and count controls render inert with one line saying the selection replaces them; starting without one keeps today's random-by-category behavior.
- Results are capped at 200 rendered rows with a visible `Showing the first 200 matches` note.
  An empty result shows a scope-aware empty state, never a bare blank list.
- Deferred rows carry a visible `Deferred` chip and a line stating they are opt-in.
- The view never renders a bank id, file name, or path as the primary label; those stay in a detail line or `Technical details`.

### 6.4 Roadmap

An ordered path (`.stage-path`), one node per stage, connected visually, with the current stage expanded by default.

- Each node shows the stage number, name, display status derived from `state` plus `defaultStatus`, anchors, ready gate, and the `### Stage N` details prose where the source has one; stages 8 and 9 share a single `Stage 8 and 9` heading today, so their detail paragraphs may be empty.
- Stage 0 keeps its calibration prerequisite.
- Expanding a node lists its anchor rows with their recorded status chip and a `Start` action that starts practice on that row.
- `Locked` becomes `Later` in labels, with one line under the path: `Stages are route order, not permission. Practice any row from the Library at any time.`
- Readiness stays reviewed rather than computed: no checkmarks, percentages, progress meters, or `on track` claims. The existing `Readiness needs review.` sentence stays on the current stage.
- `NeetCode 150` and `Mixed active banks` anchors stay as text; they have no rows to expand.
- A roadmap read failure keeps the existing recoverable error state.

### 6.5 History

Unchanged, plus: an open attempt that was never closed must not appear as a saved session.
Session records, outcome labels, evidence links, and legacy handling do not change.

### 6.6 Exercise workspace

Unchanged except:

- The workspace shows the exercise of the attempt being worked on, keyed by `attemptId`; switching attempts must not mix drafts, timers, or feedback between them.
- The compact status bar adds the attempt's own timer state only; no other attempt's timer may leak into it.
- `Save and leave` pauses that attempt and returns to Today; it never closes another.

## 7. Visual system and themes

### 7.1 Tokens

Keep the existing token names.
Add `--radius: 10px`, `--radius-sm: 6px`, and `--radius-pill: 999px`, and use them on cards, controls, chips, and the coach panel instead of the current zero radius.

Dark values keep the current measured palette unless a change is re-measured and recorded.
These are the starting light values; the final values are measured in the browser and recorded in the completion report:

| Token | Light start | Notes |
|---|---|---|
| `--bg` | `#f4f6f8` | page background |
| `--panel` | `#ffffff` | primary surface |
| `--panel-2` | `#f0f2f5` | secondary surface |
| `--panel-3` | `#f7f8fa` | input and code surface |
| `--border` | `#dde1e7` | dividers |
| `--border-strong` | `#c3c9d2` | dividers only, never an input boundary |
| `--control-border` | `#6b7480` | must hold >= 3:1 against `--panel` and `--panel-3` |
| `--text` | `#171a1f` | >= 4.5:1 on `--bg`, `--panel`, `--panel-3` |
| `--muted` | `#5b6472` | >= 4.5:1 on `--panel` |
| `--accent` | `#2450c8` | white text on it stays >= 4.5:1 |
| `--accent-2` | `#1e44ad` | hover |
| `--focus-ring` | `#1b3fa0` | visible on every light surface |
| `--match-*` | border `#1a7f37`, surface `#e9f7ec`, text `#14632b` | always with a text label |
| `--warn-*` | border `#9a6700`, surface `#fdf4de`, text `#7a5200` | stale, self-review |
| `--error-*` | border `#cf222e`, surface `#fdeceb`, text `#a40e26`, mark `#ffd7d5` | mismatch, failures |
| `--tok-kw` | `#0b50b8` | code syntax, light |
| `--tok-type` | `#116329` | |
| `--tok-str` | `#9a4a00` | |
| `--tok-num` | `#8a5100` | |
| `--tok-com` | `#6b7480` | |

No light value may copy a dark value that fails contrast on a light surface, and no text may be legible only because of a border.

### 7.2 Theme selection

- `<html>` carries `data-theme="light"` or `data-theme="dark"`, always resolved, never `system`.
- The stored choice is `system`, `light`, or `dark` in `localStorage` under `dojo-theme`; the default is `system`.
- While the choice is `system`, a `prefers-color-scheme` change re-resolves the attribute live.
- `:root` also sets `color-scheme: light` or `dark` so form controls and scrollbars follow.
- `#theme-toggle` in the top bar shows the current choice (`Theme: System`), cycles `system -> light -> dark -> system`, and is keyboard operable with a visible focus ring.

### 7.3 Contrast and layout requirements

- Body text >= 4.5:1, control boundaries and large text >= 3:1, in both themes and in hover, focus, and error states.
- Both themes must reflow without page-level horizontal scrolling at 320 CSS pixels, at 390 CSS pixels, and at 200% zoom.
- Reduced motion keeps the existing rules: no animation, transition, or transform.
- The coach drawer, feedback entrances, and status pulse keep their existing timings; a theme change adds no new motion.

## 8. DOM and selector contract

Frozen names. Package B writes these; package C styles them.

| Element | Contract |
|---|---|
| Nav | `button[data-action="nav-view"][data-view]`, values `today`, `library`, `roadmap`; History stays `data-action="open-history"` |
| Theme | `#theme-toggle`, `html[data-theme]`, `data-theme-choice` on the button |
| Today attempts | `#today-attempts`, `.attempt-row[data-attempt-id]`, `.attempt-row__title`, `__meta`, `__actions`, `.confirm-inline` |
| Recommendation | `.today-card`, `.today-actions`, `.choose-exercise` (details), `.candidate-row` |
| Library | `#library-search`, `#library-count`, `[data-library-tab]` in `[role="tablist"]`, `#library-bank`, `#library-difficulty`, `#library-status`, `#library-list`, `.library-item[data-library-kind][data-library-id]`, `.library-item__title`, `__meta`, `__actions`, `.status-chip--new|drilling|solid|deferred` |
| Timed review | existing ids kept: `timerPreset`, `difficultyFilter`, `countPreset`, `start-review`; add `#review-selected` |
| Roadmap | `.stage-path`, `.stage-node--current|earlier|upcoming|optional|deferred`, `.stage-node__marker`, `__number`, `__title`, `__status`, `__gate`, `__calibration`, `__details`, `.stage-anchors`, `.anchor-row[data-bank-id]`, `.stage-path__note` |
| Actions | `data-action` values reused: `start-attempt` (`data-bank-id`, `data-mode`), `open-url`, `nav-view`, `resume-review` (the timed review keeps it). New: `resume` (attempt resume in the workspace and on Today; `open-ring` retires), `discard-attempt`, `confirm-discard`, `cancel-discard`, `library-toggle-problem`, `toggle-theme` |

Existing ids used by tests must keep working: `#view-root`, `#rail-root`, `#rail-input`, `#ring-answer`, `#ring-timer-value`, `#coach-status`, `#app-status`, `#toast-host`, `#session-list`.

## 9. Copy changes

| Where | Today | After |
|---|---|---|
| Nav label | `Custom review` | `Library` |
| Roadmap stage label | `Locked` | `Later` |
| Roadmap note | none | `Stages are route order, not permission. Practice any row from the Library at any time.` |
| Today heading for open work | `Practice paused` | `In progress` |
| Switch confirmation | error toast `Save and leave the open attempt before starting another.` | quiet status `D02 paused. Your draft is kept.` |
| Discard confirmation | none | `Discard this attempt? No record is written.` |
| Library deferred chip | none | `Deferred` plus `Opt-in practice. The default route does not select these.` |

Everything else keeps its current wording, including `Check answer`, `Review answer`, `Save result`, `Save and leave`, `Readiness needs review.`, and the mock-interview restriction sentence.

## 10. Invariants

Unchanged: machine-checked and self-review stay separate; the server stays authoritative; editing an answer invalidates its check; assistance is recorded; one closed attempt writes one review-log entry; late responses cannot overwrite newer work; cancellation affects only owned processes; the judge is not a sandbox; the review log is append-only; session JSONs are the machine truth.

Amended:

- `AGENTS.md` invariant `an active or paused attempt cannot be replaced by starting another` becomes: starting another attempt never replaces, closes, or rewrites an existing one; the only removal is an explicit `Discard`, which writes no result.
- `AGENTS.md` layout table gains `Review sessions/.attempts.json` (running state, ignored by git).
- `practice/policy.md` gains one line under "What counts": an unfinished attempt holds no evidence; it can be resumed or discarded, and only a closed attempt writes one entry.

## 11. Verification and isolation

Run:

```sh
cmake -S . -B build && cmake --build build -j 8
cmake -S judge -B judge/build && cmake --build judge/build -j 8
./build/judge/judge --selftest
npm test
```

Isolation rules from the previous pass still hold: every test uses the isolated fixture repository, the assistant subprocess is stubbed, no test writes to real session or review records, no model quota is spent, and `PROGRESS.md` is not regenerated.
Record a pre-run and post-run manifest of the real `Review sessions/` and `practice/review-log.md` (names and hashes) and show they match.
Legacy behavior to keep covered by tests: the close path, the mock help rule, the late-response guards, judge failure classification, and history labels.

Two existing assertions are deliberately replaced with new assertions, not deleted: `tests/test_workspace.py::test_second_start_does_not_overwrite_an_open_attempt` becomes the two-attempt test behind OP-01, and the UX-02 assertion that `Start practice` stays hidden while work is paused becomes the unfinished-list rule behind OP-08.
The section 9 renames also touch copy-driven locators in B's file (the `Custom review` nav clicks, the roadmap `Locked` text); those land inside the OP-08 and OP-11 journeys rather than as separate replacements.
The malformed-storage case of OP-05 cannot survive the fixture's normal start, which waits for a healthy `/api/ring/status`, so the `Workspace` fixture class gains an optional seed hook that writes the broken file before the app boots; the fixture's command-line contract (one JSON line on stdout) stays unchanged because the browser suite spawns it.

## 12. Acceptance criteria

| ID | Criterion | Evidence |
|---|---|---|
| OP-01 | Starting a second exercise while one is open creates a second attempt, leaves the first untouched, and never returns an already-open refusal | API test in package A plus browser journey in package B |
| OP-02 | Two open attempts keep separate answers, notes, drafts, and remaining time across a reload | API test |
| OP-03 | At most one attempt runs its clock; starting or resuming another pauses the previous one and its time stops advancing | API test with a measured interval |
| OP-04 | `ring/status` returns `attempts[]` with `running` and `closing`, and keeps the legacy `attempt` field for the focused attempt | API test |
| OP-05 | Migration imports `.active-attempt.json` once, leaves it untouched, and a malformed `.attempts.json` refuses new work with an error instead of an empty list | API test with a copied fixture file |
| OP-06 | `ring/discard` removes an open attempt, writes no session and no review-log entry, refuses a closing attempt, and refuses an unknown id | API test plus record manifest |
| OP-07 | A check that is running does not block draft saving on another attempt, and a second concurrent job gets a clear busy error | API test |
| OP-08 | Today lists every open attempt, keeps exactly one primary action, shows the quiet switch confirmation and the inline discard confirmation with their stated copy, offers `Browse the library`, and never blocks starting another exercise | Browser journey |
| OP-09 | The `library` payload is complete (the seeded 150 problems, every bank row including deferred ones marked as such, 12 lessons) and the Library tab renders it, narrowing each scope with an honest count and the 200-row cap note | API test for the payload in package A, browser journey for rendering in package B |
| OP-10 | A bank row starts from Library and from a roadmap anchor regardless of stage, and deferred rows are never auto-selected by the queue | API test in package A plus browser journey in package B |
| OP-11 | Roadmap renders the path with the current stage expanded, anchor rows start practice, `Later` replaces `Locked`, and no computed readiness is shown | Browser journey plus API fixture |
| OP-12 | Light and dark both resolve on load, the toggle persists across a reload, the toggle cycles `system -> light -> dark -> system`, and system preference is honored when the choice is `system` | Browser journey |
| OP-13 | Both themes meet 4.5:1 for body text and 3:1 for control boundaries in normal, hover, and focus states | The existing contrast journey in package B extended to iterate light, dark, and `system`; package C records manual token measurements |
| OP-14 | No page overflow or covered action at 320px, 390px, and 200% zoom, in both themes | Browser journey in package B; screenshots in package C |
| OP-15 | The previous pass's criteria still hold: checks, close, assistance, self-review, late-response guards, judge classification, history labels, reset-to-starter, and the timed review still starting, resuming after navigation, and saving into History as a Library tab | Existing suites green, with the two named replacements |
| OP-16 | No test writes to real practice records, sessions, or `PROGRESS.md` | Pre/post record manifest |
| OP-17 | A timed review with an explicit problem selection sends those slugs under the existing slug-path rules, shows the selection as replacing difficulty and count, and still starts without a selection | Browser journey in package B |

## 13. Build packages

One deliverable, three packages, strict file ownership.
Nothing is committed, pushed, or deployed as part of completion.

| Package | Owns | Gate |
|---|---|---|
| A, backend | `src/attempt_log.{h,cpp}`, `src/web_bridge.{h,cpp}`, `src/web_app_server.cpp`, `src/progress.{h,cpp}`, `src/bank_queue.{h,cpp}`, `tests/test_workspace.py`, `tests/support/workspace_fixture.py`, `.gitignore`, `AGENTS.md`, `practice/policy.md`, `README.md` | OP-01 through OP-07, OP-09's payload assertion and the fixture reseed, OP-10's API half, OP-16; `npm run test:api` green |
| B, frontend | `web/app.js`, `web/index.html`, `tests/workspace.spec.cjs` | OP-08, OP-09's rendering half, OP-10's journey half, OP-11, OP-12, OP-13 and OP-14's journey halves, OP-15, OP-17; `npm run test:ui` green |
| C, visual system | `web/styles.css` only | OP-13 and OP-14's manual halves (token measurements and screenshots in both themes); no test edits |

Rules: package A documents the new model in `README.md`'s existing `Run it` and `Practice` sections, one or two sentences each, covering the attempts file with discard, the Library, and the theme toggle, and keeping the file honest about what is local-only.
A never edits `web/`; B never edits `src/`; C never edits `web/app.js`, `web/index.html`, or `tests/`.
A dependency B needs that is missing from the wire falls back to the degradation rules in section 4 and section 5.
The final `npm test` runs after all three packages land, on the integrated tree.

## 14. Out of scope

- Server-side persistence for the legacy timed review; an unfinished review still does not survive a reload.
- A lesson reader inside the app; lesson rows start practice on their bank row.
- Changes to grading tolerance, review windows, the `solid` rule, or assistance semantics.
- Accounts, sync, telemetry, or any non-local data path.

## 15. Verification map

The API tests are in `tests/test_workspace.py`; the browser journeys are in `tests/workspace.spec.cjs`.
Every mutating check starts an isolated repository with the assistant subprocess stubbed.
No verification starts the app against the user's repository or migrates the user's own attempt file.

| Criteria | Named coverage |
|---|---|
| OP-01, OP-02 | `test_second_start_keeps_the_first_attempt_open`, `test_only_one_clock_runs_and_both_attempts_survive_a_restart`, and browser journey `starting D02 from the library keeps D01 draft and both attempts resumable` |
| OP-03, OP-04 | `test_only_one_clock_runs_and_both_attempts_survive_a_restart`, `test_short_pause_resume_cycles_preserve_fractional_elapsed_time`, and the status assertions in the two-attempt test |
| OP-05 | `test_migration_imports_the_legacy_attempt_once`, `test_corrupt_storage_is_preserved_byte_for_byte_on_shutdown`, structural/version validation tests, and `test_closed_legacy_attempt_migrates_to_an_empty_store` |
| OP-06 | `test_discard_removes_the_attempt_and_writes_no_record`, `test_discard_refuses_an_attempt_whose_result_is_still_saving`, and `test_failed_discard_keeps_the_live_attempt_and_its_draft` |
| OP-07 | `test_a_running_job_does_not_block_draft_saves_on_another_attempt`, explicit assistant-attribution and mock-mode tests |
| OP-08 | Browser journeys `UX-02`, `OP-08`, the real-click D02 switching journey, and legacy status fallback/read-error recovery journeys |
| OP-09, OP-10 | `test_library_payload_covers_problems_banks_and_lessons`, `test_the_queue_never_auto_selects_deferred_rows`, and browser journeys `OP-09` and `OP-11` |
| OP-11 | `test_roadmap_anchor_rows_resolve_and_leave_non_row_anchors_alone`, `test_library_and_roadmap_anchor_use_latest_review_status`, and browser journeys `UX-16` and `OP-11` |
| OP-12 | Browser journey `OP-12 the theme follows the system, cycles, and persists` |
| OP-13, OP-14 | Light and dark `controls retain contrast and every new view reflows` journeys read actual control colors in normal, hover, and focus states, visit Today/Library/Roadmap at 320px, 390px, and a 640px CSS viewport corresponding to 200% desktop reflow, and check the exercise and coach |
| OP-15 | Existing workspace/judge journeys, including close-retry, self-review, assistance, cancellation, reset, History, and the timed-review navigation journey |
| OP-16 | Pre/post filename and SHA-256 manifests cover actual `Review sessions/`, review log, session log, goals, and generated progress |
| OP-17 | Browser journey `OP-17 an explicit selection drives a timed review`, including disabled count/difficulty controls and re-enabling after clearing selection |

Additional regressions cover failed start/save writes, persistent focus recency, reserved session names across interrupted closes, delayed start responses, and tab-local search/filter state.
Viewport checks do not prove behavior with a physical phone keyboard.
