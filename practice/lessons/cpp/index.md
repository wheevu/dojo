# C++ lesson bank

Lessons map one to one to `practice/cs-bank.md` C01 through C12.
Each core bank row C02 through C12 has a practice module with five variants.
C01's practice splits across D01, D01b, and D01c.
Bank rows stay prompts-only.
Lessons hold theory, examples, and quizzes.
Status lives in `practice/cs-bank.md` plus `practice/review-log.md`.

## Flow

Learning runs theory, worked trace, then quiz.
Practice runs the bank prompt under a bound without teaching first.
The coach asks learning or practice first, then lanes, then locks targets.
Quizzes reuse due reviews and weak items before new material.

## Order

Take them in this order.
The later two need a compiler.

1. C01 lifetime and value versus reference (`C01.1`, `C01.2`, `C01.3`)
2. C02 pointers, references, const, temporaries
3. C03 RAII and the Rule of Zero
4. C04 move semantics and the moved-from contract
5. C05 vector invalidation
6. C11 container choice
7. C06 slicing, virtual dispatch, virtual destructors
8. C08 exceptions and stack unwinding
9. C09 undefined behavior and tool choice
10. C07 templates, constraints, overload resolution
11. C10 races, atomics, happens-before
12. C12 builds, linking, the one-definition rule

C11 sits early because container choice is a direct application of C05 invalidation.
C07 sits after C09 because the template error in C07 is the same shape as a linker error in C12.

## Rungs

A lesson with more than one idea to hold exposes them as named rungs, and the lesson's pass condition is met one rung at a time.

`C01.1` asks whether one object can have more than one name.
`C01.2` asks whether a function copies an object or borrows one.
`C01.3` asks when a name stops existing.

Three rules govern them:

- A rung is passed on its own evidence, logged with its own rung ID in `practice/review-log.md`.
- A rung with no passing entry is unmeasured, however fluently the underlying idea is discussed.
- The lowest rung stays deliberately below the language. `C01.1` is C, not C++, because the useful floor is the moment a name stops existing and nothing announces it.

A lesson is one bank ID, and a rung is a sub-row of that ID.
Sub-row status follows the roadmap `solid` rule independently, so a solid `C01.3` does not make `C01.1` solid.

## Shape

Every lesson file uses the same sections.

1. Header: prerequisite, estimate, bank prompt, pass condition.
2. Where this sits: the problem it answers, its position in the arc, a concrete anchor in `norn`, `weir`, or `orda-book`, and one real-world instance.
3. Why it matters: the systems cost of getting it wrong.
4. Theory: the rules, plus the mechanism and the boundary for each.
5. Example 1: a complete program that works, with its real output.
6. Example 2: the broken or contrasting version, with a one-line diagnosis.
7. Worked trace: line-by-line, so the quiz is not a cold jump.
8. Common mistakes: the errors that actually happen, each with its fix.
9. Quiz: five items, each with its own pass line and a common wrong answer.

## Code block tags

The fence tag says how the block must behave, and `scripts/verify_lessons.py` enforces it.

| Tag | Meaning |
|---|---|
| ` ```cpp ` | Must compile, link, and run with no output beyond the documented one |
| ` ```cpp no-run ` | Must compile, but running it is unsafe, so it is syntax-checked only |
| ` ```cpp fail ` | Must not compile, and the lesson quotes the real error |
| ` ```cpp fragment ` | Illustrative snippet, not compiled |

Documented output uses a ` ```text ` fence directly after an `Expected output:` line.
`scripts/verify_lessons.py` diffs the real stdout against it.

## Map

| Lesson | Knowledge | Bank pass |
|---|---|---|
| `C01.md` | Lifetime, value versus reference, copy and destruction | Pass a named rung: `C01.1`, `C01.2`, `C01.3` |
| `C02.md` | Pointers, references, const, temporaries | Explain mutations, name invalid operation |
| `C03.md` | RAII, Rule of Zero, cleanup paths | Hold across return and throw |
| `C04.md` | Move semantics, moved-from contract | State contract and test it |
| `C05.md` | Vector invalidation | Repair retained view |
| `C06.md` | Slicing, dispatch, virtual destructor | Predict behavior, choose hierarchy |
| `C07.md` | Templates, constraints, overloads | Compile, explain constraint, handle failure |
| `C08.md` | Exceptions, unwinding, safety | Predict cleanup, name boundary |
| `C09.md` | Undefined behavior, tool choice | Repair with quoted evidence |
| `C10.md` | Races, atomics, happens-before | Smallest correct fix |
| `C11.md` | Container choice | Defend two picks |
| `C12.md` | Builds, linking, ODR | Diagnose both linker failures |

## Tracking

Log one `practice/review-log.md` entry per lesson attempt.
Use Mode explain unless the pass condition names code or debug.
A lesson that declares rungs needs a `Rung:` line in its entry, and an entry without one is incomplete.
Use Attempt independent for unaided quizzes and repairs.
Use Attempt guided when hints or lesson text carried the answer.
Result is pass, partial, or fail against the bank pass condition.
Hints name exact help given.
Next review follows the roadmap window.
Solid follows the roadmap rule: three independent passes, one delayed, two modes.
