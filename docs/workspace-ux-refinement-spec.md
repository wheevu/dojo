# Workspace UX refinement

Status: implemented. Coverage lives in `tests/test_workspace.py` and `tests/workspace.spec.cjs`.
Follow-on work: [Workspace refinement 2](workspace-ux-refinement-2.md).
Amended by refinement 2: the section 5 rule that hides or disables starting another exercise while an attempt is open, and the UX-17 framing of Custom review as a nav destination, are superseded by refinement 2's sections 6.1 and 6.2.
Assertions built on those rules are replaced with new assertions there, not deleted.
Date: 2026-10-18.
Revision: second pass, after a review of the first. It adds judge failure coverage, roadmap value compatibility, a control-boundary contrast token, the reset recovery contract, keyboard shortcut context rules, the close guard, and the repeat-exercise path.

## 1. Purpose and authority

Make dojo easier to start, easier to work in, and easier to learn from after an attempt.
The exercise should receive most of the space and attention.
Help should be easy to reach without competing with the work.
Progress should describe recorded evidence rather than imply mastery.

This is the specification for the next refinement of the existing workspace, not a description of current behavior.
[The workspace contract](workspace-ux-contract.md) remains the baseline for persistence, checking, assistance, and HTTP behavior.
When this refinement is implemented, its screen and interaction requirements replace the corresponding presentation choices in that contract.
It does not replace the practice policy, readiness rules, or result semantics.

Use these words consistently:

- **Must** marks a completion requirement.
- **Should** marks a preferred design choice that may change when actual layout or usability evidence supports a better choice.
- **Out of scope** marks work that requires a separate decision.

This document authorizes no changes to real practice records and reports no new test results.

## 2. Design direction

Build a personal practice tool with clear defaults, readable code, direct feedback, and quiet visual character.
Keep the existing charcoal palette, blue accent, and small dojo identity.
Do not introduce a new theme, dashboard, or motivational scoring system.

Apply these priorities in order:

1. Preserve work and tell the truth about results.
2. Make the next action obvious.
3. Give the question, code, and answer enough room.
4. Keep help and navigation available without crowding the task.
5. Refine typography, spacing, color, and purposeful micro-motion where they improve comprehension and responsiveness.

Defaults should guide the learner without requiring configuration.
Advanced information belongs in a disclosure, not in the main reading path.
Avoid repeated headings, repeated status messages, decorative badges, and empty statistics.

### Observed starting point and codebase audit findings

The existing implementation already supports complete diagnostic tasks, checks, draft persistence, asynchronous help, and Custom review.
Those behaviors are foundations to preserve, not features to rebuild.

The current desktop screenshots show an empty coach occupying roughly a third of the workspace, source code constrained to a short internal scroll area, and two competing blue actions: Check answer and Ask.
Today uses a wide blue start button, a fixed time estimate, and zero-valued progress counters.
History leads with session filenames.
Roadmap lists stage names without explaining their readiness gates.

In addition, auditing the current implementation revealed five concrete defects and structural gaps that this refinement pass must resolve:

1. **Duplicate answer evidence in `practice/review-log.md` (`src/web_bridge.cpp`)**: `WebBridge::buildLogEntry` appends `; answer: ...` twice to `entry.evidence` (once `.simplified().left(800)` and once newline-flattened `.left(2000)`), bloating log entries and corrupting historical evidence excerpts.
2. **Editor DOM destruction on first edit after check (`web/app.js`)**: Editing `#ring-answer` while `state.ring.feedback` is present calls `render()`, replacing `viewRoot().innerHTML` on the `input` event. This destroys the active `<textarea>`, breaks IME composition and native undo history, and resets scroll positions.
3. **Judge failure classification dropped before reaching Qt (`judge/src/runner.h`, `judge/src/runner.cpp`)**: `TestResult` carries only `status`, `ms`, and `outputTruncated`. A wrong-output mismatch, a nonzero exit or terminating signal, a sanitizer report, and an output-cap failure all collapse to `status: "fail"`, with no reason and no per-case detail for the UI to display. `diffOutput` computes `line`, `expectedLine`, `actualLine`, and `note`, but `runProblem` only writes `diff.note` to `stderr`, and `verdictToJson` omits mismatch fields and the configured per-test timeout.
4. **Incomplete roadmap parsing (`src/progress.cpp`, `src/web_bridge.cpp`)**: `Progress::loadRoadmap` exits the stage map loop on the first numeric row rather than matching the frontmatter's `current_stage`, and `WebBridge::bootstrap` discards stage anchor material, ready gates, stage details, and the `C01.1` level-calibration prerequisite.
5. **Dual competing stylesheet layers (`web/styles.css`)**: An 80-line override block at the bottom of `web/styles.css` redeclares `:root` tokens and `@media` rules against the older 1,037-line stylesheet rather than consolidating layout and visual rules.

These observations establish the priorities below.
They are not a claim that every possible screen or interaction has been audited.

## 3. Scope and invariants

### Included

- Today, the exercise workspace, the coach, feedback, result confirmation, History, and Roadmap.
- Navigation, keyboard focus, keyboard shortcuts, editor ergonomics, responsive behavior, motion/animation choreography, loading, empty, error, and recovery states on those screens.
- Small additive response fields needed to present existing queue, roadmap, or judge information accurately, plus fixes for the five audit defects listed in Section 2.
- One server-side guard: a check that failed to execute cannot become the basis of a saved result (Section 12).
- A `Try this exercise again` path on the result screen, reusing the existing start endpoint (Section 8).
- Regression tests for the changed behavior, using temporary records and a stub assistant.

### Must remain unchanged

- Machine-checked results and explicit self-review remain separate.
- The server remains authoritative for outcomes, assistance, active attempt identity, and saved results.
- Editing an answer invalidates its previous check.
- A revealed answer or recorded help retains its existing effect on independence.
- Save and leave pauses an attempt without recording a result.
- Starting another exercise must not replace an open attempt.
- Late saves, help replies, and polling responses must not overwrite newer work or alter controls for another job.
- Cancellation affects only processes owned by the application.
- Session writes and review-log writes retain their retry and recovery behavior.
- Local execution keeps its existing Host, Origin, content-type, request-size, and process-lifetime protections.
- The judge runs trusted local code as the user; it is not a sandbox.
- Existing NeetCode Custom review remains reachable and functional.

### Out of scope

- Framework replacement, a new component library, or a general editor platform.
- New scoring, streak rewards, mastery percentages, automatic stage advancement, or AI-generated readiness judgments.
- Changes to queue priority, review intervals, assistance policy, or grading tolerance.
- New exercises, a lesson viewer, or a new learning mode.
- A permanent full-answer or conversation archive, history migration, or reconstruction of missing records.
- Persistent reload recovery for the older Custom review flow beyond its existing guarantees.
- Multi-process concurrent writes to the same repository.
- Accounts, remote sync, telemetry, analytics, or live-model testing.

## 4. Navigation and information hierarchy

Keep Today, Roadmap, History, and Custom review as destinations.
Coach is a workspace action, not another page, and must be visually separated from those destinations in the top bar (for example, grouped on the trailing edge with a subtle vertical divider or distinct surface treatment).
Keep the header compact and use one consistent active-page treatment (`aria-current="page"`).
Remove streak and zero-due counters from the global header.
Show a due-review reason alongside a relevant recommendation instead.

Every page must have one descriptive level-one heading.
Synchronize `document.title` with the active view and task state (such as `Today · dojo`, `<Exercise title> · Practice · dojo`, or `History · dojo`) so window and tab switching remain informative.
Navigation must remain operable at narrow widths and at 200% zoom without horizontal page scrolling.
Wrapping navigation is preferable to adding a new menu system solely for this pass.

Navigation away from an active bank exercise must finish the existing save-and-pause flow before replacing the view.
If saving fails, retain the exercise, abort the view transition, and show inline recovery (`Retry save`) beside its save status.
Opening or closing the coach is not navigation and must not pause, resume, close, or restart the timer.

Preserve the Custom review return path: an unfinished timed review must remain reachable from Today and Custom review without generating a replacement test.
Do not imply that this older review survives a browser reload unless that capability is implemented and separately verified.

## 5. Today

### Primary content

Show one title, one short task description, one grounded reason when available, a short plain-text task label (`Output prediction`, `C++ code`, or `Explanation`) when a recommendation is shown, and one primary action.
Use a readable content width (`max-width: 720px`) rather than filling the entire desktop with a card or button.
The primary button should be content-sized on desktop and may span the available width on a narrow phone (`<= 600px`).

Choose the primary state in this order:

| State | Content | Primary action |
|---|---|---|
| Result save is incomplete | Exercise title and a short explanation that the result still needs saving | Finish saving result |
| Bank attempt is open or paused | Actual exercise title, remaining timer state, and saved-draft state | Resume practice |
| Custom review is unfinished | Timed review title, question count, and remaining time | Resume review |
| No unfinished work, recommendation available | Recommended exercise title, summary, answer kind, and selection reason | Start practice |
| No recommendation available | No exercise is available and a useful destination | View roadmap |
| Loading | Stable placeholder (`min-height: 220px`) for the recommendation; no false empty state | None until ready |
| Load failed | What could not load, with the current view preserved where possible | Try again |

An incomplete result must not be described as an ordinary paused exercise.
Never show “Your work is saved” while a write is pending or has failed.

### Recommendation explanation

Explain the actual selection reason using backend-provided categories (`reasonCategory` and `reasonLabel`), such as “Due for another review”, “Drilling - needs an independent pass”, or “Next in your current stage.”
Do not infer the reason from session count or parse internal debug strings in the browser.
If the backend cannot supply a reliable reason, omit it rather than invent one.

Remove the fixed “About 12 minutes” estimate.
The current timer duration is a session limit, not evidence of expected completion time.
This pass adds no estimate data; any remaining duration label must identify an actual configured timer (such as `12:00 timer` or `11:42 remaining` on a paused attempt).

Keep existing exercise titles unless they are misleading.
Do not rename content simply to match illustrative copy in a design discussion.

### Secondary content

Keep Choose another exercise as a collapsed disclosure with a short list of available alternatives.
Each alternative must have a meaningful title, its task kind (`Output prediction`, `C++ code`, or `Explanation`), and an accessible action name identifying the exercise (such as `aria-label="Choose Copy or borrow"`).
Do not put a full bank catalog on Today.
Do not offer an alternative that would silently discard unfinished work; when an attempt is already open or paused, hide or disable starting another exercise until the open attempt is saved and closed.

Keep Mock interview reachable within the exercise choices, with its assistance restriction stated clearly before starting and again where help is requested:
> Mock interview runs under interview rules: free-form questions are disabled, and requesting a hint or answer marks the attempt assisted.

Remove the Technical details disclosure from Today.
Identifiers and session filenames may remain available in result or History details.

The coach starts closed on every fresh page load, including desktop.
Do not restore an open empty panel from browser storage.
Drafts and recorded conversation remain intact even though the panel is closed.

## 6. Exercise workspace

### Reading order

1. Exercise title and brief context.
2. Quiet mode, timer, and save status in a compact status bar.
3. The exact task, including expected answer format.
4. Source or example when required, alongside the answer when space allows.
5. Optional notes.
6. Check feedback and the next action.

Remove the generic Exercise heading when it merely repeats what the page already establishes.
Use a border only where it separates a distinct region, such as an editable field or code block.
Avoid wrapping the entire question inside another bordered card if spacing already provides the grouping.

The mode must distinguish Practice from Mock interview without relying on color (for example, the text `Practice` or `Mock interview`; the help restriction is stated in the coach, not carried in the badge).
The timer must remain visible in tabular numerals (`font-variant-numeric: tabular-nums`) but subordinate to the task (`14–16px` metadata weight, not a giant hero counter).
At zero, keep the answer editable and update the status inline (`00:00 · Time limit reached - you can still check and save your work`) without automatically recording a failure.

### Layout by answer type

| Type | Preferred desktop layout | Narrow layout |
|---|---|---|
| Output prediction | Source and answer side by side, with sufficient width to read both | Task, source, then answer |
| Code | Task above a large editor; supporting source alongside only when it remains readable | Task then editor |
| Explanation | One comfortable writing column (`max-width: 72ch`) with task and answer close together | Same order, using available width |

Use available content width, not device names, to decide when to stack columns.
Use CSS container queries (`container-type: inline-size` on `.exercise-layout`) or equivalent resize measurement so two columns are retained only when each column can be at least 320 CSS pixels wide after gaps and padding (`@container (min-width: 660px)`).
Opening the coach on a medium desktop may therefore stack the exercise into a single column automatically.
Do not squeeze the code and answer into unusably narrow columns to preserve a three-column screenshot.

Remove the fixed short vertical cap (`max-height: 320px`) on read-only exercise code.
Let the page scroll naturally for long source, with the complete program present in the reading flow.
Long code lines may scroll horizontally inside their own region; they must not widen the page.
Editable code may use its own vertical scroll area (`min-height: 280px` for code, `min-height: 180px` for output/explanation), with a vertical resize handle (`resize: vertical`).
Do not make the source, answer, and outer exercise panel three separate vertical scrolling panes.

### Editor ergonomics and Quality-of-Life touches

Use a labelled plain textarea unless a demonstrated requirement calls for more.
Syntax highlighting, completion, minimaps, and editor plugins are not required.
Apply these focused Quality-of-Life touches:

- **In-place stale-verdict invalidation (no DOM rebuild on typing)**: When the learner edits `#ring-answer` after a check, do not re-render `viewRoot().innerHTML`. Keep the `<textarea>` element, cursor selection, scroll offset, IME state, and native browser undo/redo stack untouched; update only the feedback banner (marking it stale) and the action row in place.
- **Keyboard check shortcut**: Pressing `Cmd+Enter` (macOS) or `Ctrl+Enter` (other platforms) inside `#ring-answer` runs only the check step (`Check answer` or `Review answer`) when no job is running. It never submits a result and never saves an outcome, so a second press after feedback cannot close the attempt. It does nothing during IME composition, ignores held-key repeats, and is inert while an answer check or coach job owns the execution slot. Display a quiet hint (`Cmd+Enter to check`) beside the field label or action row, while keeping `Tab` as the standard way to leave the field with the keyboard.
- **Reset to starter**: When an exercise provides a non-empty `starter` template (`D02`, `D04`, `D05`) and the current answer differs from `starter`, offer a secondary `Reset to starter` control with a lightweight inline confirmation (`Restore starter template?` / `Restore` / `Keep my edits`). Reset replaces only the answer text and leaves notes, assistance state, timer, and saved records untouched. It counts as a new draft revision, clears displayed feedback, and invalidates an in-flight check so that verdict cannot be applied to the reset text. A queued autosave must not restore the discarded text after the reset. Keep an `Undo reset` action available until the next answer edit or navigation.

### Actions and save state

Check answer is the primary action before a current check exists.
For explanation tasks (`answerKind === "explain"`), use `Review answer` as the primary button label before checking so the self-review step is unmistakable.
Save result becomes primary only when a valid outcome is available.
Save and leave remains secondary throughout the attempt.

The action row may be sticky on tall desktop viewports, but its space must be reserved so it cannot cover notes, feedback, or the last line of an answer.
At short viewport heights (`max-height: 680px`) or on narrow viewports (`<= 860px`, where a phone keyboard may open), use normal document flow instead of a sticky bar that blocks editing.

Use these save states:

| State | Presentation |
|---|---|
| Local edits not yet confirmed | Saving… |
| Latest revision acknowledged | Draft saved |
| Save failed | Could not save your draft, with inline `Retry save` button |
| Result write in progress | Saving result… |
| Result write incomplete | Result not fully saved, with inline `Finish saving result` button |

A render or metadata response must not reset a failed or pending save indicator to Draft saved.
Retry save retries the draft write without submitting a result or leaving the page.
Prevent duplicate result submissions while a save is pending.
Do not require re-entering an answer or outcome after a recoverable write failure.

## 7. Coach

### Opening and closing

The labelled Coach control must remain reachable from the exercise.
Keep it in view through a compact sticky header or equivalent placement that does not cover content.
When closed, the coach reserves no empty column (`grid-template-columns: minmax(0, 1fr)`).

On a wide viewport (`> 1180px`), opening the coach creates a side panel with a bounded, readable width (`380px`, a deliberate change from today's `360px` column). The panel width must not push the exercise column below the container-query threshold in Section 6.
On a narrow viewport (`<= 1180px`), use a slide-over drawer (`width: min(420px, 92vw)`) with a translucent backdrop that overlays the workspace instead of placing the conversation after the whole exercise.
Use `Close coach` consistently on the panel's close button instead of switching between `Hide`, `Open`, and other ambiguous labels.

Opening must focus the question field (`#rail-input`) when it is enabled.
In a mock, focus the `Request help` control (or the first available help button if help was already opened) instead.
Closing must remove `inert` before returning focus to the opening `Coach` control in the header, and must preserve the exercise's scroll position, selection, answer, notes, and timer.
Escape closes an open coach without clearing a draft or cancelling a running response.

A narrow overlay (`<= 1180px`) must behave as a modal dialog: `role="dialog"`, `aria-modal="true"`, accessible name `Coach`, trapped keyboard focus that cycles through the drawer and the header `Coach` toggle (so the toggle stays a second way to close), `inert` applied to `<main id="view-root">` and the rest of the top bar except that toggle, backdrop click to close, and a clear `Close coach` button.
The desktop side panel (`> 1180px`) is not modal (`role="complementary"`), removes `inert` from `<main>`, and must not trap focus.
Resize across the breakpoint must preserve conversation and draft state while switching between those behaviors cleanly.
The Coach control's `aria-expanded` state must always match the visible panel.

Closing the panel does not cancel a job.
If work is running while the panel is closed, expose it in text with an accessible status description, and keep the two kinds of work distinct: a coach reply reads `Coach · Answering…`, while a code check reads `Checking code…` beside the check feedback and is never described as the coach answering.
A gently pulsing status dot is reserved for this kind of long-running work (Section 11).
Reopening must reveal the same job and its `Cancel response` control.

### Help hierarchy

Within the coach, make `Get a hint` the first help action.
`Show answer` is a lower-emphasis action.
`Ask` uses secondary styling (`button--secondary`) so that it does not compete with `Check answer` or `Save result` in the exercise.
All controls still need visible hover and focus states.

Before revealing a full answer (when `!attempt.answerRevealed`), clicking `Show answer` must not dispatch a request immediately; instead, display an inline confirmation inside the help area:

> Showing the answer will record this attempt as assisted.

Offer `Show answer` (confirm) and `Keep working` (cancel).
No reveal request is sent until confirmation.
Dismissal, pressing `Escape`, closing the coach, or choosing `Keep working` must not change assistance state.
After the answer has already been revealed for this attempt (`attempt.answerRevealed === true`), clicking `Show answer` again needs no repeat warning.

Retain the existing Mock interview `Request help` step before hint or answer choices.
Keep free-form questions disabled during an open mock as required by policy.
Do not add a new modal warning for every ordinary practice question or hint.
Instead, state once near the composer that questions count as help for the exercise.

### Conversation states

| State | Required behavior |
|---|---|
| Empty | One useful invitation, no duplicate Coach ready messages |
| Sending or running | Visible progress text (`Coach is answering…`), `Cancel response`, no duplicate request submission |
| Successful | Safely rendered reply; preserve current typing and scroll position unless already following the latest message |
| Cancelled | Brief cancellation confirmation (`Response cancelled.`); retain the unsent or retry question |
| Failed | Inline error and `Retry`; preserve the question and exercise draft |
| Unavailable | Explain that the coach is unavailable without disabling deterministic exercise checks |

Keep the composer accessible within the visible panel, including when the phone keyboard is open.
Before appending a new message or re-rendering the transcript, check whether the transcript container is scrolled near the bottom (within `48px`); only auto-scroll to the bottom when the user was already following the tail of the conversation or just submitted a message.
Never render model output as raw HTML.

## 8. Checks and feedback

Feedback must describe the checked answer, not whatever happens to be in the editor when a delayed response arrives.
Editing during a check remains allowed.
If the answer changes after a check completes (or while a check is in flight), mark any displayed feedback as stale (`Answer edited since last check - check again before saving`), discard the old verdict for saving purposes, and restore `Check answer` / `Review answer` as the primary action.
Do not overwrite the learner's current text with the checked snapshot.

While a coding check is running (`state === "running"`), show an inline progress state in the feedback region (`Checking your code against the test suite…`) with a `Cancel check` button so the learner has immediate visual confirmation and control without opening the Coach panel.

### Output prediction

On a match, use `Output matches`.
On a mismatch, show `Your output` and `Expected output` in labelled adjacent regions on desktop (`>= 640px`) and stacked regions on narrow screens (`< 640px`).
Retain line breaks and make missing or extra output understandable without relying only on red and green.

The comparison display must respect the server's existing whitespace-token matching behavior (`.simplified().split(' ')`).
Do not mark line-break or spacing differences as an incorrect result when the server accepts them.
For incorrect output, highlight meaningful token differences (such as wrapping differing or extra tokens in `<mark>` with a distinct border/background and stating the first token mismatch in text, e.g. `First difference at token 4: expected "34", got "24"`) while preserving the raw multiline output for inspection.
Changing the grading tolerance to line-exact comparison is out of scope.

Show expected output only after the existing check or confirmed reveal permits it.
Keep the current guided-attempt consequence of correcting an answer after a failed check has revealed the expected output.

### Code

Lead with one specific result based on structured fields from the judge (`failureKind`), taken from the first non-passing case in the report's own order:

- **Compilation failed (`failureKind: "compile"`)**: `Compilation failed` - show the first relevant compiler error diagnostic line near the heading, with full compiler output in an expandable `Compiler and test output` section.
- **Named case failed (`failureKind: "wrong-output"`)**: `Test case <name> failed` - when the judge report includes a structured diff (`mismatch: {line, expectedLine, actualLine, expectedPresent, actualPresent, note}`), display the first mismatch (`Line <N>: expected "<expected>", got "<actual>"`) directly inside the feedback card, with remaining output in the expandable section. When `expectedPresent` is false the expected output ended before that line; when `actualPresent` is false the submitted program printed too few lines. State those two cases in words instead of rendering an empty quoted string.
- **Runtime failure (`failureKind: "runtime"`)**: `Test case <name> failed while running` - include the exit code or terminating signal when the report carries one. Never present this as a wrong answer.
- **Case timed out (`failureKind: "timeout"`)**: `Test case <name> timed out` - state the configured limit from `timeoutMs`.
- **Sanitizer error (`failureKind: "sanitizer"`)**: `Sanitizer error on test case <name>` - display the captured `sanitizerDiagnostic` summary prominently, with full stderr in the expandable section.
- **Output limit exceeded (`failureKind: "output-limit"`)**: `Test case <name> printed more output than the checker captures` - keep this a genuine failed case, not an infrastructure error.
- **Infrastructure failure (`failureKind: "infra"`)**: `Could not run this check` - distinguish spawn, missing-binary, and workspace errors from learner failures, keep `verified: false`, and show a `Retry check` button. Serving evidence must also refuse to record an outcome from this state (Section 12).
- **All supplied cases passed (`kind: "correct"`)**: `Passed the supplied tests` - state the number of supplied test cases passed (e.g., `Passed all 3 supplied test cases with AddressSanitizer and UndefinedBehaviorSanitizer`) rather than implying a proof for every possible input.

When more than one case fails, the first non-passing result in report order supplies `failedTest`, `failureKind`, and `mismatch`.
List every case with its name, status, reason, and duration in the expandable section; do not turn that list into a second primary result.

Do not show raw report JSON as the default feedback.
Do not invent an input, expected value, or diagnosis absent from the judge report.
A compiler diagnostic or failed test alone must not be treated as revealing the solution.

### Explanation and self-review

Show the rubric under `Self-review`.
Require an explicit outcome choice (`How did it go?` with options `Completed` (`pass`), `Partly completed` (`partial`), `Not completed` (`fail`)) with no preselected pass.
Describe the saved result as `Recorded from your self-review`.
Never label it machine verified or use a passing-check icon without a text distinction.

### Result confirmation

Show `Practice saved` only after the complete save operation succeeds.
Summarize four grounded facts in a scannable summary list:

1. **Outcome**: `Completed`, `Partly completed`, or `Not completed`.
2. **Verification source**: `Checked against the exercise output or test cases` vs `Recorded from your self-review`.
3. **Assistance**: `No help used`, `Hints used (N)`, or `Answer revealed`, reported independently of the outcome. A failed attempt still shows `No help used`, and a passing attempt that used hints never reads as independent.
4. **Next review**: Human-readable date (e.g. `Oct 21`) or window (`in about 30 days`).

Do not reduce all passing results to an unqualified mastery claim.

Choose one primary next action:

| Condition | Primary action | Secondary route |
|---|---|---|
| Passing result and a recommendation is available | Next exercise | Back to today |
| Partial or failed result | Back to today | Try this exercise again; View the saved result in History |
| No next recommendation or refresh failed | Back to today | Try this exercise again; Retry loading recommendations where applicable |

`Next exercise` starts the new top queued exercise only after an explicit click and only after the current result is durably closed and `bootstrap` has refreshed the queue.
Never automatically start another timer or reopen the completed attempt.
A lesson or concept-review link is allowed only when a real supported destination exists; building that destination is not part of this pass.

`Try this exercise again` starts a fresh attempt on the exercise just completed, and only after the previous result is durably closed.
It reuses the existing start endpoint, leaves the saved result in History unchanged, does not alter queue priority or assistance state, and does not treat the new attempt as independent in advance.
Offer it for partial and failed results, and for a passing result that the learner wants to repeat.

## 9. History

Lead each entry with the title stored in the session record, falling back to the curated exercise or bank-row title only when the stored title is empty or is the bare identifier, and otherwise use a meaningful multi-question review label (such as `Light Review · 1 question` or `Custom Review · 3 questions`).
Show date, mode, elapsed time, and recorded outcome as secondary information.
Keep filenames (`session1-18-10-2026.json`) in `Technical details` rather than list titles or main headings.
Use human-readable labels without rewriting stored result values.

Display mappings by session origin:

- **Bank attempts (`modeName` is `Bank Practice` or `Mock Interview`)**:
  - `solved clean` → `Completed independently`
  - `solved messy` → `Completed with help`
  - `partial` → `Partly completed`
  - `failed` → `Not completed`
- **Legacy or Custom review sessions**:
  - `solved clean` → `Solved clean`
  - `solved messy` → `Solved messy`
  - `partial` → `Partly completed`
  - `failed` → `Not completed`

Do not apply bank-assistance semantics blindly to the legacy Custom review classifications.
Where the record does not establish verification or assistance, show `Not recorded` or omit that attribute.
A historical pass alone does not prove a machine check.

History must remain readable with old records that lack newer fields.
Selecting a record must not change practice state, start a timer, or write to a log.
Use a list/detail layout on wide screens (`> 960px`) and a clear list-to-detail flow (or stacked master-detail with preserved list scroll position) on narrow screens.
Returning to or selecting within the list must preserve the selected item and list scroll position.

Empty state: `No practice saved yet`, with `Back to today`.
Read failure: explain that History could not load and offer `Try again`.
Do not present a read failure as an empty history.

### Evidence availability boundary

Current session records store timing, configuration, questions, and outcomes, not a complete answer-and-conversation archive.
Review-log evidence contains prose and may contain flattened or truncated answer excerpts.
The active-attempt file is not a permanent archive for every session.

Fix the duplicate-answer bug in `WebBridge::buildLogEntry` so each new review-log entry records the flattened answer excerpt at most once and includes the `<!-- dojo-attempt:<id> -->` marker and `attempt-id=<id>` token.
In `AttemptLog::entries()`, parse `<!-- dojo-attempt:<id> -->` (or `attempt-id=<id>`) so loaded entries carry their `attemptId`.

This refinement must not promise exact old answers, notes, or complete coach transcripts when they are unavailable.
Show a retained excerpt as a `Retained evidence excerpt`, preserving its meaning and marking missing information honestly.
Only attach separate review-log evidence to a session when an unambiguous stored identifier links them (such as matching `attemptId` stored in the session or a unique single-attempt link).
Matching solely by date and exercise ID is insufficient when repeated attempts on the same exercise and date are possible.
If no unambiguous association exists, show the available session facts and explain clearly:
> Detailed answer and review evidence was not retained with this session record.

A permanent archive for future attempts is a separate persistence design and approval step.
It is not a hidden dependency for completing this spec.

## 10. Roadmap

Give the current stage the most space in a dedicated primary card.
Show its stage number and name, a short purpose/details summary, relevant anchor material (`D01–D05`), and the actual readiness gate from `practice/roadmap.md`.
Include prerequisite or calibration rules that materially qualify the gate:
for Stage 0 (`Diagnostic`), explicitly show the level-calibration rule (`Stage 0's gate is not evaluated until C01.1 has a passing entry`).

Keep upcoming stages (`Next`, `Locked`), optional stages (`Stage 8: Secondary breadth`), and deferred stages (`Stage 9: AI/platform`) compact and expandable (`<details>`).
Preserve the distinction between `Current`, `Earlier step` (never labelled "Completed" solely because its stage number precedes the current stage), `Up next`, `Optional`, and `Deferred`.
Do not turn the optional or deferred AI/platform route into an automatic recommendation.

Use `practice/roadmap.md` as the single canonical source of stage and gate meaning, parsed by the C++ backend (`Progress::loadRoadmap` and `WebBridge::bootstrap`).
Fix `Progress::loadRoadmap` so it locates the row matching the frontmatter's `current_stage` number rather than stopping at the first table row, and parses all stage rows, their anchor cells, ready gates, default statuses, and `### Stage N:` detail paragraphs.
Do not duplicate readiness thresholds as independently maintained browser strings.
Retain recognizable policy terms such as `independent review` and `solid` (three independent passes, at least one delayed by 7+ days, across at least two modes), and include a brief policy key explaining them.

This pass displays requirements; it does not compute automatic readiness or advance the stage.
State plainly on the current stage card that readiness is reviewed rather than computed: `Readiness needs review. Compare your recorded work with the requirements below.`
Do not surface an internal status string as user-facing copy, and do not render a checkmark, percentage, or "on track" claim next to it.
Do not infer mastery from a session count, activity streak, or completed diagnostic alone.
Remove streak/achievement badges from the main roadmap presentation; retain existing `bootstrap.achievements` API fields for backward compatibility.

If `practice/roadmap.md` cannot be read or parsed, show a recoverable error state (`Could not load the roadmap`) with a `Try again` action instead of fabricated stage descriptions.

## 11. Visual, motion, and accessibility specification

### Visual rules

- Consolidate `web/styles.css` into a single coherent stylesheet; remove the duplicate `:root` override block and dead dashboard selectors that conflict with the focused workspace.
- Reuse the existing palette and font stack:
  - Background: `--bg: #090b0f`
  - Primary surface: `--panel: #11151b`
  - Secondary/subtle surface: `--panel-2: #0d1116`
  - Input/code surface: `--panel-3: #080b0f`
  - Decorative dividers: `--border: #222831`, `--border-strong: #343c47`.
  - Editable-field boundaries: `--control-border: #616e7d`, measured at `3.52:1` against `--panel` and `3.79:1` against `--panel-3`. The current `--border-strong` measures `1.64:1` and `1.77:1` on those surfaces, so it can stay a divider but must not be the only boundary of an input, select, or focusable region. Re-measure the final value in the browser across normal, hover, focus, and error states.
  - Text: `--text: #edf1f5` (`17.5:1` on `--bg`), `--muted: #a8b2bf` (`8.9:1` on `--bg`, `8.1:1` on `--panel`)
  - Primary action accent: `--accent: #315fd3` with `#ffffff` text (`5.6:1` contrast ratio), hover `--accent-2: #2853bd`
  - Semantic feedback tokens (always paired with explicit text labels):
    - Success / Match: border `#2ea043`, surface `#101f15`, accent text `#7ee787`
    - Warning / Self-review / Stale check: border `#9e6a03`, surface `#1f190e`, accent text `#e3b341`
    - Error / Mismatch / Failed check: border `#da3633`, surface `#221215`, accent text `#ffa198`, token diff highlight `#541b20`
- Keep one page background, restrained section surfaces, and clear field boundaries.
- Reserve the blue filled button (`button--primary`) for the single current main action on the screen.
- Use regular sentence case throughout; replace all-caps `text-transform: uppercase` eyebrow labels with sentence-case muted labels (`13px–14px`).
- Use proportional text (`Inter, ui-sans-serif, system-ui, -apple-system, sans-serif`) for instructions and monospace (`"SF Mono", "JetBrains Mono", ui-monospace, Menlo, monospace` with `font-variant-ligatures: none`) for source, output, and diagnostics.
- Use `16px` (`line-height: 1.6`) for body text, `14px–14.5px` (`line-height: 1.55`) for code, and `font-variant-numeric: tabular-nums` for timers and counters.
- Enforce a consistent spacing scale (`4px`, `8px`, `12px`, `16px`, `24px`, `32px`) rather than unrelated per-screen gaps.
- Prefer spacing and typography to nested bordered cards.

### Motion, animation, and micro-interaction choreography

Keep motion brief, functional, and grounded in spatial relationships:

- **Interactive controls**: `120ms ease` transitions on `background-color`, `border-color`, `color`, and a subtle `translateY(1px)` on `:active`. No hover movement, bounce, or scale.
- **Coach drawer and backdrop (`<= 1180px`)**: one slide-over entrance and exit (`transform: translateX(100%)` to `translateX(0)` over `180ms cubic-bezier(0.22, 1, 0.36, 1)`) paired with a `150ms ease` backdrop opacity fade. An exit animation must finish before the hidden panel can hold focus or intercept clicks.
- **Check feedback, reveal confirmation, and reset confirmation**: a short `150ms cubic-bezier(0.22, 1, 0.36, 1)` entrance (`opacity: 0; transform: translateY(4px)` to `opacity: 1; transform: translateY(0)`) when those blocks render, without stealing keyboard focus.
- **Long-running work**: reserve a gentle opacity pulse (`1.6s ease-in-out infinite` between `0.45` and `1.0`) for a running code check or a coach request, and stop it the moment the work settles. Autosave and ordinary save states (`Saving…`, `Draft saved`, `Could not save your draft`) update in place with no motion, so typing is never accompanied by pulsing.
- **Reduced motion compliance**: under `@media (prefers-reduced-motion: reduce)`, remove animations and transforms entirely (`animation: none !important; transition: none !important; transform: none !important; scroll-behavior: auto !important;`). Disabling transitions alone leaves a pressed-button transform and a translated drawer in place.

### Accessibility requirements

- Body text must meet a 4.5:1 contrast ratio; large text and relevant control boundaries must meet 3:1 where required.
- Every action must have an accessible name and visible keyboard focus (`outline: 3px solid #8fb0ff; outline-offset: 2px`).
- Labels remain visible while typing; placeholders never replace labels.
- Touch and pointer targets must have at least a `44px` by `44px` hit area on narrow viewports and primary controls.
- Do not encode verification, assistance, selection, or failure through color alone.
- Long code and diagnostic regions must be keyboard-scrollable (`tabindex="0"`, `role="region"`, `aria-label`) without creating a keyboard trap.
- Announce check completion, save errors, and coach status politely (`aria-live="polite"`) without announcing the countdown every second.
- When a user explicitly checks an answer, expose the feedback predictably; do not steal focus if they have continued editing during the request.
- Preserve focus and selection across asynchronous updates and local typing rather than rebuilding the active editor DOM.
- At 200% zoom and 320 CSS pixels of width, content must reflow without page-level horizontal scrolling (`document.documentElement.scrollWidth <= window.innerWidth`).
- Large text, long titles, and long unbroken diagnostics must wrap (`overflow-wrap: anywhere` where appropriate) and never cover actions or force page overflow.

## 12. State and concurrency requirements

UI components may be reorganized, but the following state distinctions must remain explicit:

- Attempt lifecycle: `absent`, `active`, `paused`, `closing`, `closed`.
- Draft state: `clean`, `saving`, `failed`, with a revision counter (`draftRevision`) identifying the newest local edits.
- Check state: `absent`, `running`, `current`, `stale`, `failed to execute`.
- Coach state: `closed` or `open`, independently of `idle`, `requesting`, `running`, `cancelled`, or `failed` work, plus `confirmingReveal` (`boolean`) for the client-side `Show answer` confirmation step.

Every asynchronous response must be checked against its relevant attempt ID, job ID, and request generation (`requestEpoch`) after the `await` and before applying state.
Metadata updates must preserve newer local answer, notes, and coach-draft revisions.
An old poll must not clear a newer job's pending state, replace its transcript, or hide its cancellation control.
Cancelling or pausing must clear pending help controls and any open `confirmingReveal` prompt so help remains usable after resuming.
Repeated clicks must not produce duplicate starts, checks, reveals, or closes.

Saving or navigating during a running job must retain the established cancellation and persistence ordering.
A failed save must not masquerade as successful navigation.
Reading without typing must continue to count toward the existing active-time checkpoints.

The server refuses to record any outcome while the current feedback is an infrastructure failure (`verified: false` with `failureKind: "infra"`), because that state says nothing about the answer.
The reply is a readable error such as `That check did not run. Check again, or save and leave without recording a result.`
`Retry check`, draft saving, `Save and leave`, and navigation stay available, and recording works normally once a later check returns a real verdict.
A cached session, log block, or frozen outcome from that state must not exist, so a retry cannot later consume a stale closing record.
The guard is confined to that state: editing the answer invalidates the failed check, after which an outcome can be recorded again as an explicit self-review, and a later successful check restores normal machine-checked recording.

The fresh-page loading state (`!state.bootstrap`) must be distinct from a ready workspace with no data, and must set `data-workspace-ready="true"` on `.app-shell` once initial bootstrap and attempt restoration settle.
Test helpers must wait for the visible ready-state element before making conditional decisions about whether a panel is open.
Do not fix startup races with arbitrary sleeps or repeated toggle clicks.

## 13. Implementation boundaries and additive data contract

Use the existing Qt backend, Judge CLI, and plain browser UI.
The following are the target change locations:

| Area | Existing location | Expected work |
|---|---|---|
| Contract documentation | `docs/workspace-ux-contract.md` | Document additive fields for queue, roadmap, judge feedback, and history |
| Judge structured diff JSON | `judge/src/runner.h`, `judge/src/runner.cpp` | Include optional `mismatch` object on failed `TestResult` items in `verdictToJson` |
| Queue reason categories | `src/bank_queue.h`, `src/bank_queue.cpp` | Expose `reasonCategory` and human-readable `reasonLabel` alongside existing `reason` |
| Canonical roadmap parser | `src/progress.h`, `src/progress.cpp` | Fix row-matching bug in `loadRoadmap`; parse stage table columns, calibration rule, and stage detail prose |
| Review-log link & dedup | `src/attempt_log.h`, `src/attempt_log.cpp`, `src/web_bridge.cpp` | Fix duplicate `answer:` in `buildLogEntry`; parse `attemptId` in `AttemptLog::entries()` |
| Presentation payload | `src/web_bridge.h`, `src/web_bridge.cpp` | Add additive queue, roadmap, structured judge feedback, and history title/evidence fields |
| Navigation & shell | `web/index.html` | Destination vs Coach action separation, dialog/complementary attributes, ready state |
| Screen rendering & state | `web/app.js` | Today 7-state machine, workspace layouts, in-place stale check, Coach drawer/modal & reveal confirm, token diff, History, Roadmap |
| Consolidated styles & motion | `web/styles.css` | Consolidate CSS, container queries, spacing scale, semantic feedback tokens, reduced-motion transitions |
| Regression coverage | `tests/test_workspace.py`, `tests/workspace.spec.cjs` | Full API and browser verification for `UX-01` through `UX-21` |

### Exact additive HTTP field specifications

All existing fields remain unchanged for backward compatibility. The following additive fields are introduced:

1. **`GET /api/bootstrap` → `queue.top` and `queue.next[]`**:
   - `reasonCategory`: `"due-review"` | `"drilling"` | `"stage-anchor"` | `"variety"` | `"new"`
   - `reasonLabel`: Human-readable selection reason string (e.g., `"Due for another review"`, `"Drilling - needs an independent pass"`, `"Next in your current stage"`, `"Variety exercise from a neighboring bank"`, `"New exercise"`).
   - `answerKind`: `"output"` | `"code"` | `"explain"` (from curated exercise when available, otherwise `"explain"`).
2. **`GET /api/bootstrap` → `roadmap[]` and `roadmapMeta`**:
   - Each element of `roadmap[]` adds:
     - `number`: integer stage number (`0`–`9`)
     - `anchors`: string (e.g., `"D01-D05"`, `"C01-C12, P01-P06"`)
     - `readyGate`: string from the `Ready gate` column of `practice/roadmap.md`
     - `defaultStatus`: string from `Default status` column (`"Current"`, `"Next"`, `"Locked"`, `"Optional"`, `"Deferred"`)
     - `state`: unchanged from today (`"Current step"` | `"Earlier step"` | `"Up next"` | `"Optional"`). Do not rename these values. `defaultStatus` supplies the `Current`/`Next`/`Locked`/`Optional`/`Deferred` distinction, and the UI derives its display label from the pair.
     - `details`: string containing the stage's prose paragraphs under `## Stage details`
     - `calibrationPrerequisite`: string (for Stage 0: `"Stage 0's gate is not evaluated until C01.1 has a passing entry."`, empty for other stages)
     - `gateEvaluated`: `false` (this pass does not compute automatic stage readiness)
   - `roadmapMeta`: `{ok: bool, error?: string, currentStage: string, stageNumber: int, stageName: string, calibrationPrerequisite: string, solidRuleSummary: string}`
3. **`POST /api/ring/check` and `GET /api/assistant/job` → `feedback` (for `code` checks)**:
   - `failureKind`: `""` when every supplied case passed, otherwise `"compile"` | `"wrong-output"` | `"runtime"` | `"timeout"` | `"sanitizer"` | `"output-limit"` | `"infra"`, taken from the first non-passing case in report order.
   - `failedTest`: string name of that case (e.g. `"001"`), or `""`.
   - `passedCount` and `totalCount`: integers.
   - `timeoutMs`: integer configured per-test wall limit, present when `failureKind === "timeout"`.
   - `mismatch`: optional object `{line: int, expectedLine: string, actualLine: string, expectedPresent: bool, actualPresent: bool, note: string}` when `failureKind === "wrong-output"` and the judge captured a line diff.
   - `results`: list `[{test, status, reason, ms}]` for the expandable per-case view, capped at the problem's own test count. No raw stdout.

   These require matching additive fields on the judge CLI, which keeps every existing key and status string:
   - `TestResult` gains `reason` (`"pass"` | `"mismatch"` | `"runtime"` | `"sanitizer"` | `"output-limit"` | `"timeout"` | `"spawn"`), plus optional `exitCode`, `signal`, `expectedPresent`, `actualPresent`, and `mismatch`.
   - `Verdict` gains `timeoutMs`, and `verdictToJson` emits the new fields.
   The change adds reporting only. Pass and fail decisions, tolerances, and timeouts keep their current behavior.
4. **`GET /api/bootstrap` → `history[]` and `GET /api/history`**:
   - Each session item adds:
     - `displayTitle`: the stored session title when it is present and meaningful; otherwise the curated exercise title; otherwise `<modeName> · <N> question(s)`.
     - `isBankAttempt`: `bool` (`true` when `modeName` is `"Bank Practice"` or `"Mock Interview"`).
     - `evidenceExcerpt`: string (populated only when an unambiguous `ReviewLogEntry` is linked to this session; empty otherwise).
     - `assistanceSummary`: string from the linked `ReviewLogEntry.hints` when unambiguously linked, otherwise `""`.

5. **Missing-data behavior for every added field**: every addition is optional on the wire, and absent data degrades to today's rendering rather than to a false value.

| Field | When the data is unavailable |
|---|---|
| `reasonCategory` / `reasonLabel` | Omit the reason line entirely. Never substitute a count-based guess. |
| `answerKind` | Default to `explain`, which is the honest fallback for an uncatalogued row, and keep the self-review labelling. |
| Roadmap detail fields | Set `roadmapMeta.ok: false` with an `error`, omit `roadmap`, and render the recoverable roadmap error state. |
| `failureKind`, `failedTest`, `mismatch`, `results` | Treat the result as a generic unsuccessful check and keep the expandable diagnostics. |
| `timeoutMs` | State the timeout without a limit rather than guessing one. |
| `displayTitle` | Fall back through the stored, curated, then mode-and-count titles; never show an empty heading. |
| `evidenceExcerpt` / `assistanceSummary` | Leave empty and show the stated "not retained" explanation. |

The browser must not treat a missing field as `false`, must not invent a value, and must keep working against an older backend that does not send it.

`Try this exercise again` needs no new endpoint: it calls the existing start route with the completed `bankId` after durable closure.

Do not send private expected answers to the browser before the existing check/reveal boundary permits them.
Treat exercise text, model output, diagnostics, filenames, and stored notes as untrusted display text.
Preserve escaping and bounded output behavior when adding comparison displays.

No changes to the session JSON schema on disk, the review-log markdown format, timer accounting, or grading tolerance are required by this spec.
The judge change adds reporting fields only and must not alter any pass, fail, or timeout decision.

## 14. Acceptance criteria

All criteria below are required unless a stated conditional applies.
Map them to named tests or recorded manual observations in the completion report.

| ID | Acceptance criterion | Evidence |
|---|---|---|
| UX-01 | Fresh Today has one primary recommendation action and no empty coach column, streak counters, or fixed completion estimate | Desktop and phone screenshots; DOM assertions |
| UX-02 | Paused work and incomplete result saves take precedence over a new recommendation | Isolated state fixtures and browser journeys |
| UX-03 | Recommendation reasons reflect backend facts (`reasonCategory`/`reasonLabel`); unavailable reasons are omitted | API fixture and UI assertion |
| UX-04 | Complete source is reachable without a short nested vertical code viewport; answer and actions remain usable | Long-source desktop, narrow, and zoom checks |
| UX-05 | Output, code, and explanation tasks each use the specified layout, container-width stacking (`>= 320px` per column), and labels (`Check answer` vs `Review answer`) | One browser journey per answer type |
| UX-06 | Opening and closing Coach preserves typing, selection, timer state, and exercise scroll; closed running work remains discoverable on the Coach button; editing after a check invalidates the verdict in place without rebuilding the textarea DOM | Browser state and DOM identity assertions |
| UX-07 | Narrow Coach (`<= 1180px`) traps focus across the drawer and the header `Coach` toggle, marks the rest of the page `inert`, closes with Escape or `Close coach`, removes `inert` before restoring focus, and restores focus to the toggle | Keyboard and resize tests |
| UX-08 | Cancelling the inline `Show answer` confirmation changes neither answer visibility nor assistance; confirming follows existing policy | Browser and API assertions |
| UX-09 | A delayed response cannot overwrite newer drafts or clear a newer job's controls | Existing delayed-help and delayed-poll regressions |
| UX-10 | Save failure is persistent and inline; `Retry save` preserves work; failed navigation stays on the exercise | Deterministic write-failure fixture |
| UX-11 | Output comparison agrees with server grading for meaningful differences and accepted whitespace differences, highlighting token mismatches | API/UI cases using independently specified expected outputs |
| UX-12 | Compilation failure, wrong output (with a structured first mismatch, including the missing-expected-line and missing-actual-line cases), runtime failure with exit code or signal, timeout with its configured limit, sanitizer failure, output-limit failure, and infrastructure failure (with `Retry check`) are distinguishable, and the expandable view lists every case with its reason | Judge fixtures and browser feedback assertions |
| UX-13 | Self-review requires an explicit choice and never appears machine verified | Explanation journey and saved-record assertion |
| UX-14 | Confirmation shows the true result source, assistance state, and next review date; `Next exercise` requires a click after durable close | Completion and retry journeys |
| UX-15 | History leads with the stored title, maps bank outcomes apart from legacy outcome labels, preserves old records, deduplicates new review-log answers, and does not invent unavailable evidence | Legacy and newer temporary record fixtures |
| UX-16 | Roadmap shows the current stage's purpose, anchors, ready gate, and `C01.1` calibration prerequisite without automatic readiness or streak badges, keeps the existing `state` values while display labels derive from `state` plus `defaultStatus`, and handles a missing or unparsable roadmap file with a recoverable error | Canonical-content fixture and rendered assertions |
| UX-17 | Custom review still starts, resumes after navigation, and saves into History | Existing Custom review journey |
| UX-18 | Main actions work with keyboard only (including `Cmd/Ctrl+Enter` to check and `Tab` to navigate), the check shortcut never submits a result, ignores IME composition, and cannot double-submit, and the flow holds under reduced motion, 200% zoom, and at 320px and 390px widths | Browser tests plus manual browser checks where needed |
| UX-19 | No page overflow or covered actions with long content; text meets `>= 4.5:1`, and editable-field boundaries reach `>= 3:1` in normal and hover states | Measured contrast and layout assertions; screenshots |
| UX-20 | All existing persistence, assistance, cancellation, execution-boundary, and timer tests remain green | Full `npm test` run against a current build |
| UX-21 | No actual practice record changes or live model requests occur during verification | Record manifest comparison and isolated fixture configuration |
| UX-22 | `Reset to starter` replaces only the answer, invalidates displayed and in-flight checks, survives autosave ordering, leaves notes, assistance, and timer untouched, and offers `Undo reset` | Browser test with a delayed check response |
| UX-23 | Closing refuses to record an outcome while the latest check failed to execute, and `Save and leave`, `Retry check`, and navigation still work | API test plus browser journey |
| UX-24 | `Try this exercise again` starts only after durable closure, leaves the previous result intact, and makes no independence claim about the new attempt | Browser journey and saved-record assertion |

Phone-keyboard behavior needs a real keyboard-capable browser check when available.
A desktop viewport resize alone does not prove that behavior.
If that check is unavailable, report it as unverified rather than claiming complete mobile validation.

## 15. Build sequence and completion gates

### A. Additive backend, judge reporting, and contract updates

Update `docs/workspace-ux-contract.md` (marking planned fields as planned), `judge/src/runner.*`, `src/bank_queue.*`, `src/progress.*`, `src/attempt_log.*`, and `src/web_bridge.*`.
This stage owns the judge per-case reason and timeout reporting, the close-path guard that refuses an outcome from a check that failed to execute, the duplicate-answer fix, the roadmap row-matching fix, and the existing `state` value compatibility rule.
Verify with `./build/judge/judge --selftest` plus fixture coverage for the new reasons, and new API unit tests in `tests/test_workspace.py`.
Gate: the existing suite stays green, UX-23 passes, and no existing judge fixture changes its verdict. (UX-20 is the whole-suite criterion and is judged again at stage E.)

### B. Exercise and coach

Implement the space allocation, container-query task-specific layouts, in-place stale check invalidation, `Cmd+Enter` shortcut, `Reset to starter` with its recovery contract, closed-by-default coach, modal drawer semantics, and inline reveal confirmation.
Preserve current lifecycle logic while adding the required focus and scroll handling.
Gate: UX-04 through UX-09 and UX-22 pass, including the existing late-response regressions.

### C. Today, navigation, feedback, and evidence

Implement the 7-state Today card, grounded reasons, unfinished-work priority, compact navigation, token-level output comparisons, case-level judge diagnostics, inline save recovery, confirmation screen, `Try this exercise again`, History, and canonical Roadmap detail.
Gate: UX-01 through UX-03 and UX-10 through UX-17 plus UX-24 pass, including legacy-record and missing-data cases.

### D. Visual, motion, and accessibility pass

Consolidate `web/styles.css` instead of appending another competing layer of overrides.
Inspect screenshots for Today, each answer type, coach-open states, feedback, confirmation, History, and Roadmap.
Gate: UX-18 and UX-19 pass with realistic long content, not only the shortest fixture.

### E. Final verification and review

Run the narrowest relevant tests during each stage, then verify the complete deliverable:

```sh
cmake -S . -B build && cmake --build build -j 8
./build/judge/judge --selftest
npm test
git diff --check
```

Run `python3 scripts/verify_exercises.py` if exercise content or exercise-to-judge mapping changes.
Run `python3 scripts/verify_lessons.py` if lesson content changes.
Those changes should remain limited to what this spec requires.

Use `tests/support/workspace_fixture.py` and its stub assistant for all mutating test flows.
Compare a pre-run and post-run manifest of the actual practice records, including filenames and hashes.
No test may append to actual session or review history, spend model quota, or regenerate `PROGRESS.md`.

This is one deliverable, not one independent review per stage.
Request completion review only after all in-scope work is implemented, self-verified, and stable.
Because changes may affect asynchronous controls and additive public responses, the review must include those risks as well as visible usability.
If review cannot be invoked in the implementation session, hand off the acceptance mapping, exact diff scope, commands and results, screenshots, and remaining risks to the caller.

Do not commit, push, deploy, or change real practice records as part of completion.
The final report must distinguish implemented behavior, verified behavior, and any remaining limitation.
