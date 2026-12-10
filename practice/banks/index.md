# Practice banks

This directory holds the coach-facing practice banks for dojo.
The Qt reviewer app still handles the NeetCode 150 problem set.
These banks add raw coding, systems, backend, testing, project defense, and opt-in AI/platform practice without pretending every item is a LeetCode question.

Start with [`practice/roadmap.md`](../roadmap.md) for the current stage and [`practice/review-log.md`](../review-log.md) for due reviews.
This index describes the catalog; the roadmap decides what to practice now.

## Selection model

- Follow the roadmap's due-review and current-stage priority before choosing unsolved work.
- Default selection comes from `practice/cs-bank.md` and the active banks below.
- Select one to three prompts per session.
- Rotate modes across `explain`, `code`, `debug`, `design`, `measure`, and `defend`.
- Prefer unsolved prompts, failed prompts, and prompts whose last result is stale.
- `ai-platform.md` is opt-in and starts deferred.
- Catalog size is not a quota. A session still needs one clear target and a floor that survives a bad week.

## Banks

| Bank | File | Target rows | Default role |
|---|---|---:|---|
| Raw C++ and Linux | `../cs-bank.md` | 76 | Active |
| Algorithms and variants | `algorithms-variants.md` | 40 | Active/supporting |
| Concurrency and performance | `concurrency-performance.md` | 25 | Active/supporting |
| Debugging, testing, and QA | `debugging-testing.md` | 30 | Active/supporting |
| Backend, data, and Python | `backend-data-python.md` | 25 | Secondary |
| Project defense | `project-defense.md` | 20 | Active |
| Quant systems | `quant-systems.md` | 15 | Secondary |
| Git, build, and tooling | `git-build-tooling.md` | 10 | Supporting |
| AI/platform | `ai-platform.md` | 30 | Opt-in/deferred |
| **Total** |  | **271** |  |

The NeetCode 150 remains separate in `../../neetcode-150-list.json`.

## Row contract

Each supporting bank uses the full row shape below. The raw-coding rows in `../cs-bank.md` use a compact ID, prompt, pass condition, and status shape. The opening legacy table keeps its older three-column shape for compatibility.

- ID: stable bank prefix plus number.
- Mode: `explain`, `code`, `debug`, `design`, `measure`, or `defend`.
- Difficulty: `foundation`, `intermediate`, or `advanced`.
- Prompt: the task, without an answer.
- Pass condition: the observable result that closes the task.
- Source: a section, project, or document that anchors the topic.
- Status: `new`, `drilling`, `solid`, or `deferred`.
- A row with a module in `practice/exercises.json` offers ordered variants; a row without one stays a single prompt.

A prompt is not passed because it was read or because generated code looked correct.
A real attempt, explanation, repair, or measurement is required.

## Source lanes

- C++ language and ownership: C++ Core Guidelines and the local C++ guide.
- Linux and networking: POSIX and Linux man-pages.
- Algorithms: the NeetCode 150 catalog plus local CS-bank reasoning prompts.
- Systems and projects: the existing systems repositories and their tests.
- Backend and data: local project behavior, QA work, and service contracts.
- Quant systems: the active systems decision and current quant engineering role descriptions.
- AI/platform: the local AI role matrix, evaluation documentation, and observability references.

## Deferred material

The AI/platform bank is present for variety and future use, but the default selector must not choose it.
Finance theory, derivatives, and trading research are outside the current systems-entry path.
