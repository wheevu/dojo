# Practice policy: modes, assistance, and what counts

Three modes exist, and every attempt is tagged with one: Learn, Practice, Mock interview.

## Learn

Reading a lesson, dissecting a solution, asking anything.
Answers and full code are free, including generated code.
Learn work never logs a pass.

## Practice

An attempt runs against the timer.
Conversation with the assistant stays open, because asking what a line does or why an approach fails mid-attempt is legitimate learning.

Two shortcuts sit beside the input:

- **Hint.** The coach points at the idea, the invariant, or the shape without handing over the solution.
- **Show answer.** The full solution is revealed.

Every assistance use is recorded: the attempt's entry lists the hints and reveals exactly as they happened.
The app computes what that means for status and dates; the assistant does not.

## Mock interview

An attempt under interview rules: the assistant holds explanations and answers until they are requested with the "Request help" button.
Requesting help is always allowed and always recorded; the attempt is marked assisted.
A mock passed with no help requested is an independent pass.

## What counts

- A pass with no hints and no reveal counts as independent.
- A pass after hints or a reveal counts as guided.
- Guided attempts follow the roadmap's window rules and never count toward the solid rule.
- Learn and dissection never log passes.
- One attempt writes one entry in `practice/review-log.md`, appended by the app when the attempt closes, computed from what the machine recorded: ladder or help usage, the reproduction verdict, and the next review date from the roadmap windows.
- No second entry is written for the same attempt.
- An unfinished attempt holds no evidence. It can be resumed or discarded, and only a closed attempt writes one entry.

The spaced review after a guided or abandoned attempt is what converts a seen solution into a reproducible one.

## Cold set

Rows marked `solid` are the cold set: drilled to recall, answers allowed after each rep because recall is already proven.
Everything else runs honestly: use the help you need, and let the record say so.

## Who owns what

The app records what happened and computes statuses and dates from the roadmap windows.
The assistant explains, hints, grades, and answers.
Neither pretends the other did its job: honesty lives in the record, not in restrictions.

## Where this is enforced

- Coach sessions today: the coach runs the modes by hand and logs hints and reveals exactly as they happened.
- In-app from the v2 workspace: `WebBridge` holds the attempt state, the ring endpoints advance it, the app writes the entry at close, and the rail posts through the app's own backend.
