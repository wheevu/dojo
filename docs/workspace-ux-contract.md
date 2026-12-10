# Focused workspace

This revision supersedes the workspace layout and synchronous coach transport in `dojo-v2-plan.md`.
Existing session JSON files and append-only review history remain unchanged.

The next presentation pass is specified in [Workspace UX refinement](workspace-ux-refinement-spec.md).
That document defines the screen, interaction, motion, accessibility, and additive API refinements built on top of this contract.
The implemented [Workspace refinement 2](workspace-ux-refinement-2.md) replaces the single-attempt flow with multiple open attempts, the practice library, the roadmap path, and light and dark themes.

## Product flow

Today lists unfinished work and one recommendation, with one primary action for the work that needs attention first.
Library, Roadmap, and History remain reachable without sharing the main task area.
Timed review lives in the Library.
An exercise contains its question, code when needed, and an answer field.
In split exercises a draggable, keyboard-adjustable divider separates the source and answer panes; the chosen ratio persists in browser storage, and the stacked narrow layout hides the divider.
Check answer evaluates deterministic output or runs the judge for coding exercises.
Explanation exercises return a checklist for explicitly labelled self-review, never a machine-verified pass.
Save result records the outcome; Save and leave only pauses and saves a draft.
Pause, reload, and app restart preserve the answer, notes, time remaining, help history, and coach draft.
The coach starts closed on fresh page loads and remains reachable at narrow widths as a modal drawer rather than following the whole page.
On a wide viewport it opens as a bounded 380px side panel, and it never reserves an empty column while closed.
No user-visible screen needs a bank ID, transport name, path, or raw log entry to make sense.

## Content

`practice/exercises.json` has `{ "version": 2, "modules": [...] }`.
Each module matches one bank row and has `id`, `title`, `summary`, `answerKind` (`output`, `code`, or `explain`), and an ordered `variants` array.
The first variant keeps the module id, so drafts and log entries written before variant pools existed still resolve.
Each variant has a unique `id`, `title`, `prompt`, `code`, `starter`, `placeholder`, `expectedOutput`, `explanation`, `checklist` as a string array, and optional `judgeProblem` as a repository-relative trusted fixture path.
Starting a row selects an unseen variant first, then the least recently attempted one.
A fresh start opens another variant without replacing the open draft.
The review log's `Exercise:` field records which variant was attempted.
All diagnostic rows D01, D01b, D01c, D02, D03, D04, D05, every C++ core row C02 through C12, the blank-file bridge P01 through P06, and Linux L01 through L09 get complete content.
C01's practice is split across D01, D01b, and D01c.
D04 uses the shipped two-sum judge fixture with a class Solution starter.
D02 and the C++ core and blank-file code rows may use full-program judge fixtures under `practice/exercises/`.
The browser receives expected output and solution explanation only after checking or requesting the answer.
Rows without a curated module remain usable as explanation/self-review tasks, with that limitation stated.

## HTTP additions and changes

Existing bootstrap/catalog/history routes keep their old fields.
All new responses carry `ok`, with a readable `error` on failure.
The server derives attempt mode from the named attempt, never the request's claimed mode.
Starting a second attempt pauses the running one without replacing its draft.
Only one clock and one check or coach job run at a time.
The workspace refinement spec adds further additive fields; the ones marked **planned** below are still outstanding, and everything unmarked is implemented.

- `GET /api/bootstrap` adds:
  - `roadmap: [{id, title, state}]` and `achievements: [{id,title,earned}]`.
  - Each roadmap step adds `number`, `anchors`, `readyGate`, `defaultStatus`, `details`, `calibrationPrerequisite` (stage 0 only, otherwise empty), and `gateEvaluated` (`false`), plus `roadmapMeta` (`ok`, `error` on failure, `currentStage`, `stageNumber`, `stageName`, `calibrationPrerequisite`, `solidRuleSummary`). `state` keeps its current values (`"Current step"`, `"Earlier step"`, `"Up next"`, `"Optional"`) and is not renamed.
  - `queue.top` and `queue.next[]` carry an ID with title, summary, and a prose `reason`.
  - `reasonCategory` (`"due-review"` | `"drilling"` | `"stage-anchor"` | `"variety"` | `"new"`), human-readable `reasonLabel`, and `answerKind` (`"output"` | `"code"` | `"explain"`, defaulting to `"explain"` for a row with no curated exercise).
  - `history[]` (and `GET /api/history`) keeps its existing fields.
  - Each session item adds `displayTitle`, `isBankAttempt`, `evidenceExcerpt` (populated only when an unambiguous `attemptId` links a `ReviewLogEntry`), and `assistanceSummary`.
  - `library` contains bounded `problems`, `banks`, `lessons`, and `counts`, plus `ok` and optional `error` / `lessonsError`.
  - Each bank row and roadmap anchor row adds `variantCount`.
    A row with a curated module carries its module `title`; the badge uses the module's `answerKind`.
  - Each roadmap step adds `anchorRows` containing the available bank prompts for its anchors.
- `GET /api/ring/status` and start/save/help/job results return `attempt` with all old fields, plus `exercise` (public exercise fields only), `answer`, `notes`, `coachDraft`, `helpHistory: [{kind,text}]`, `paused`, `durationSeconds`, `remainingSeconds`, `elapsedSeconds`, and `feedback` or null.
- `POST /api/ring/start` accepts `{bankId,mode,durationSeconds?,fresh?,exerciseId?}`; defaults to 720 seconds.
  `fresh` skips the open-attempt reuse and selects another variant.
  `exerciseId` names one variant and must belong to the row.
  It returns `reused` only when an existing open bank/mode pair is returned, and `pausedAttemptIds` when a new start pauses other work.
- `GET /api/ring/status` also returns `attempts`, each with the full public attempt fields and `running` and `closing` flags.
  The legacy `attempt` field is the running attempt, otherwise the most recently updated unfinished attempt.
- `POST /api/ring/discard` accepts `{attemptId}` and returns `{ok,discardedId}` after durable removal.
  Failed writes preserve the draft; closing results must finish saving before they can be removed.
  Discard writes no session or review-log entry.
- `POST /api/ring/save` accepts `{attemptId,answer?,notes?,coachDraft?,paused?}` and returns `{ok,attempt}`.
  Saving drafts does not record a pass/fail or change assistance status.
- `POST /api/ring/check` accepts `{attemptId,answer}`.
  Output checks return `{ok,attempt,feedback}` immediately.
  Code checks return `{ok,jobId,state:"running",attempt}` and use the job endpoint below; when the judge cannot start at all, the check returns `{ok,attempt,feedback}` with `failureKind:"infra"` instead of a job.
  Explanation checks return feedback `kind:"self-review"` with the exercise checklist.
- `feedback` is `{kind:"correct"|"incorrect"|"self-review"|"error",summary,details,expectedOutput?,checklist?,diagnostics?,verified,outcome}`.
  Coding checks add `failureKind`, `failedTest`, `passedCount`, `totalCount`, `timeoutMs`, `mismatch`, and `results`.
  `failureKind` is `""` when every supplied case passed, otherwise `"compile"`, `"wrong-output"`, `"runtime"`, `"timeout"`, `"sanitizer"`, `"output-limit"`, or `"infra"`; `mismatch` (when present) is `{line,expectedLine,actualLine,expectedPresent,actualPresent,note}`.
  Closing refuses to record an outcome while the current feedback is an infrastructure failure (`verified: false` with `failureKind: "infra"`).
  A source-code edit invalidates the previous check; machine results cannot be promoted to pass by a supplied outcome.
  Corrections after a revealed failed answer are guided; an initial correct independent check stays independent.
- `POST /api/ring/close` retains its old fields and response, adds `summary:{outcome,verified,nextReview,status}`.
  Machine-checked exercises use the latest valid server-side result; self-review requires an explicit outcome after seeing the checklist.
  Multiline user text must not inject fields into the Markdown log.
  Each closed entry records the flattened answer excerpt at most once, with an `attempt-id` marker.
- `POST /api/assistant/ask` and `POST /api/ring/help` start a nonblocking job and return `{ok,jobId,state:"running",attempt?}`.
  Fixed exercise hints/answers may return `{ok,reply,attempt}` immediately.
  Ask accepts optional `attemptId` to bind help to the selected exercise; an unknown supplied id is refused rather than falling back to another exercise.
  Job responses include `attemptId` so a reply stays attributable after switching exercises.
- `GET /api/assistant/job` returns the current job as `{ok,jobId,purpose:"coach"|"check",state:"running"|"done"|"error"|"cancelled",reply,error?,feedback?,attempt?}`.
- `POST /api/assistant/cancel` accepts `{jobId}` and returns `{ok,jobId,state:"cancelled",attempt?}`.
  Only the owned child is cancelled; repeated cancellation is harmless.
  One job at a time, with a clear busy error rather than queued duplicate work.
  Draft save, status, and navigation remain usable while a job runs.
  Cancelling or pausing must not let a late reply alter a closed/new attempt.

## Assistant and focus

The first reply answers the actual question concisely, without a bank-status preamble or unsolicited program execution.
Mock help goes through Request help and is recorded regardless of client mode declarations.
Revealing a full answer requires an inline confirmation step before dispatching `/api/ring/help` with `kind:"answer"`; dismissing it changes neither answer visibility nor assistance.
Practice conversation records assistance; Learn outside an attempt does not create a pass.
Escape all model and exercise text before rendering; support inline code and fenced blocks without raw model HTML.
Keep a label on the composer, visible keyboard focus, polite loading/error announcements, cancellation, and a retained retry draft.

## Verification charter

Use isolated temporary repository fixtures and stub the assistant at the subprocess boundary.
No test writes into the user's actual session or review records.
Journey: Start practice, read actual code, type an answer, save and leave, reload/resume unchanged, check, save a verified result.
Also test an incorrect check, explanation self-review, code judge result, help refusal during a mock even with a forged Learn mode, responsiveness and cancellation during a slow coach call, and no second attempt overwriting a draft.
Browser checks cover keyboard-only completion, the current 390px and desktop layouts, reachable coach/composer, light and dark contrast, and safe hostile text rendering.
Browser checks also cover 320px and 390px widths, 200% zoom reflow, reduced-motion behavior, and container-width column stacking.
