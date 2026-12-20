# Contributing

Contributions are welcome: bug reports, testing, translations, fixes, and documentation improvements.
Small focused patches are easier to understand and review.
For a change, explain the problem, the solution, and how you tested it.

See [Development principles](development-principles.md) for our approach to correctness, clarity and maintainability.

## Getting started

Follow the [README build steps](../README.md#development) to build the app and run `make test` on Fedora.

Run the application as a regular desktop user.
For real package changes, use safe test packages in a disposable Fedora environment.
See [Development](development.md) for Docker and other build commands, and [Testing](testing.md#common-commands) for
running GTK tests under a virtual display.

Read [Architecture](architecture.md) for a short overview and [Project rules](project-rules.md) for the package state
and privilege boundaries.
The remaining documents are references, not required reading for every change.

## Where to start

Choose the source file that owns the behavior you want to change.

| Change                                    | Start with                                                      |
| ----------------------------------------- | --------------------------------------------------------------- |
| Search entry, options, or search history  | [Search view](../src/ui/package_query/package_query_view.cpp)   |
| Table columns, sorting, or filtering      | [Package table](ui.md#package-table-view)                       |
| Description, files, or dependency links   | [Details view](../src/ui/details/package_details_view.cpp)      |
| Details loading or cancellation           | [Details controller](ui.md#package-details-view-and-controller) |
| Selection or package action buttons       | [Package selection](ui.md#package-selection)                    |
| When a button is enabled                  | [Action availability](ui.md#action-availability)                |
| Marking and unmarking packages            | [Pending actions](ui.md#pending-transaction-controller)         |
| Preview, Apply, or offline updates        | [Transaction flow](transactions.md)                             |
| Repository refresh or editor              | [Repositories](ui.md#repository-refresh-and-configuration)      |
| Package queries or version classification | [Backend internals](backend.md)                                 |

Keep local GTK behavior in the view and let controllers coordinate work between components.
Pass only the state an operation needs.
See [Project rules](project-rules.md) for the rules changes must preserve.

## Before submitting

- Build the changed code and run the relevant tests.
  See [test map](testing.md#catch2-tests).
- Exercise the affected workflow, especially cancellation, selection changes, or failed operations when relevant.
- Update documentation or translations when the change affects them.
- Use a clear commit message explaining what changed and why.

For reports, include the **DNF UI** version, Fedora version, steps to reproduce, and the expected and actual behavior.
Remove private repository URLs or credentials from logs before sharing them.
