# Development principles

## Our goal

**DNF UI** is developed with a strong emphasis on correctness, clarity and long-term maintainability.

We aim to provide a reliable and responsive package management application with a codebase that is approachable
for both existing maintainers and new contributors.

A developer familiar with C++, GTK and DNF should be able to understand the implementation, investigate problems
and contribute improvements with confidence.

These principles guide both the development of new features and the continuous improvement of existing functionality.
We favor well-understood solutions, established library functionality and focused, thoroughly reviewed changes
over unnecessary complexity.

## 1. Correctness comes first

Simplification must never come at the expense of correctness.

Existing functionality, behavior, error handling, cancellation, thread safety and resource ownership must be
preserved unless a deliberate change has been agreed upon.

Before removing code, understand why it exists.
Code that appears unnecessary may protect against a subtle but important failure.

## 2. Prefer simple and understandable code

Code is written primarily for humans to read and maintain.

- Prefer straightforward C++ over advanced language features.
- Keep templates and generic programming to a minimum.
- Avoid unnecessary abstractions, indirection and wrapper classes.
- Prefer clear control flow over complicated conditional expressions.
- Avoid deeply nested conditions.
- Use descriptive names that explain the purpose of variables and functions.
- Avoid clever one-liners.

Standard C++ features that genuinely simplify resource management and improve correctness are welcome.
Simplicity does not mean abandoning useful language features.

## 3. Use what our libraries already provide

GTK, GLib and libdnf5 provide established mechanisms for many of the problems we need to solve.

Before introducing a custom implementation, investigate whether the libraries already provide a suitable solution.

Avoid custom cancellation mechanisms, resource ownership machinery and synchronization mechanisms when an appropriate
standard solution exists.

Every unnecessary mechanism we avoid is one less thing future contributors need to understand and maintain.

## 4. Make ownership explicit

It should be clear who owns an object, who may access it and when it is destroyed.

Avoid unnecessary allocations, copies, ownership transfers and intermediate data structures.

Keep related data together.
Background tasks should own their request data and results when their lifetimes permit it.

Thread boundaries must remain explicit.
GTK widgets belong to the GTK thread, and potentially blocking backend operations must not interfere with UI
responsiveness.

## 5. Keep responsibilities separate

The frontend should handle presentation and user interaction.
The backend should handle package management operations.

Controllers should coordinate work without unnecessarily taking ownership of responsibilities belonging to other
components.

Components should have clear interfaces and should not depend on implementation details of unrelated components.

Maintain these boundaries without introducing architectural layers merely for the sake of architectural purity.

## 6. Keep complexity proportional to the problem

Package management is inherently complex.
Dependency resolution, transaction recovery, asynchronous operations and resource management require careful
implementation.

Our objective is to ensure that the implementation is no more complicated than the problems require.

Avoid speculative abstractions intended to solve problems that do not yet exist.

Do not refactor working, understandable code merely because it could be written differently.

A reduction in line count is not, by itself, an improvement.

## 7. Work in small, focused steps

Each change should address one clearly identified problem, requirement or closely related group of changes.

Our workflow is:

1. Identify and understand the problem or requirement.
2. Study the relevant implementation and its existing behavior.
3. Trace ownership, execution paths and relevant failure scenarios.
4. Determine the simplest correct and maintainable solution.
5. Implement a focused change.
6. Build and run the relevant tests.
7. Perform a thorough review of correctness and maintainability.
8. Correct any valid findings and review the change again.
9. Proceed only when the change is understood and verified.

Every commit should stand on its own, build successfully and pass its relevant tests.

Do not combine unrelated changes or introduce speculative improvements.

## 8. Review with discipline

Reviews should identify actual problems and meaningful opportunities for improvement.

Pay particular attention to:

- Functional regressions.
- Resource ownership and object lifetimes.
- Thread safety and cancellation.
- Error handling and recovery.
- Unnecessary duplication and complexity.
- Architectural boundaries.
- Whether another developer can reasonably understand the implementation.

Distinguish confirmed problems from potential concerns.
Be explicit about what has been tested and what has only been reviewed.

Avoid unnecessary changes based solely on personal preferences when the existing implementation is clear and correct.

A successful review does not need to produce findings.

## 9. Treat tests as part of the implementation

Tests are essential to maintaining confidence as the application evolves.

Existing tests must not be weakened to accommodate an implementation change.
Add or improve tests when a change exposes an important gap in coverage.

Build the complete application, not only the test targets.
Use runtime verification where automated tests cannot adequately cover user interaction or asynchronous behavior.

Tests should themselves be understandable and maintainable.

Passing tests are important, but they do not replace a thorough understanding and review of the implementation.

## 10. Write documentation and commit messages for humans

Comments should explain why something is necessary, particularly when the reasoning is not obvious from the code.

Avoid comments that merely repeat what the code already expresses.

Documentation should be accurate, concise and consistent with the implementation.

Commit messages should explain the actual problem and how the change solves it.
Avoid vague technical language and unnecessarily elaborate explanations.

A future contributor should be able to understand a change without needing access to the discussions that produced it.

## 11. Developer responsibility

Contributors are responsible for understanding and verifying the changes they introduce, regardless of how the code
was produced or which development tools were used.

Every change must be understandable, reviewable and justified.

Code should not be accepted simply because it compiles, passes tests or appears sophisticated.

Developers should be able to explain why an implementation is correct, why its complexity is necessary and how it can
be maintained.

## 12. Know when to stop

Continuous improvement does not mean continuous refactoring.

Once an implementation is correct, clear and maintainable, leave it alone.
Further changes should be motivated by actual problems, new requirements or demonstrated limitations.

Our goal is a stable application that can evolve naturally, not a codebase in a permanent state of restructuring.

## Our measure of success

Success is not measured by the number of commits, the number of abstractions introduced or the number of lines removed.

Success is measured by whether:

- The application remains reliable and responsive.
- Existing functionality is preserved.
- Developers can understand the implementation.
- Bugs can be investigated and corrected without unnecessary difficulty.
- New features can be implemented without accumulating unnecessary complexity.
- New contributors can become productive without depending on the original authors.

We strive to simplify the implementation without limiting the capabilities of the application.

Correctness, clarity and maintainability are the foundations of DNF UI's long-term development.
