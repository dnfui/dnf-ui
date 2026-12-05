# DNF UI architecture

DNF UI is an unprivileged GTK 4 application for browsing packages and reviewing changes on DNF5 systems.
It uses libdnf5 to read package data and dnf5daemon to resolve and apply transactions.

## Main parts

```mermaid
flowchart TD
    Window[Main window] --> Views[Search, table and details views]
    Window --> Controllers[UI controllers]
    Controllers --> Views
    Controllers --> Backend[libdnf5 backend]
    Controllers --> Client[dnf5daemon clients]
    Client --> Daemon[dnf5daemon]
```

This diagram shows the main responsibilities, not every dependency between files.

- [UI internals](ui.md): component ownership, selection, background work, and window controls.
- [Backend internals](backend.md): package queries, metadata, installed state, and Base lifetime.
- [Transaction flow](transactions.md): package requests, previews, Apply, offline updates, and recovery.
- [External API assumptions](api-assumptions.md): the upstream behavior these implementations rely on.
- [Project rules](project-rules.md): the boundaries changes must preserve.

## Package data and transaction data

libdnf5 supplies package rows, details, installed state, and read-only transaction history.
The UI uses plain values from [dnf_backend.hpp](../src/dnf_backend/dnf_backend.hpp), not libdnf5 objects.

dnf5daemon owns transaction resolution, privileged package changes, repository configuration changes,
repository key handling, and Polkit authorization.
The UI must not apply package changes locally.

List Upgradable starts from the daemon's exact upgrade targets.
libdnf5 adds matching metadata but must not add or hide daemon-reported upgrades.
Only a READY daemon snapshot is current upgrade information.
The ordinary package Status column can show a newer repository candidate without promising that the daemon can apply it.
See [query flow](backend.md#query-flow) for the details.

## Startup

[main.cpp](../src/main.cpp) calls `app_run_dnfui`.
[app.cpp](../src/app.cpp) creates the GTK application and activates the main window.
It also starts backend warm up, periodic installed-state refresh, and a quiet upgrade count check.
They do not automatically reload the package table.
An installed-state change can clear a stale List Upgradable view.

## UI structure

The main window assembles components and connects their signals and callbacks.
Views own their local GTK behavior; controllers coordinate application actions and load data.

- [main_window.cpp](../src/ui/window/main_window.cpp) wires the application behavior.
- [main_window_layout.cpp](../src/ui/window/main_window_layout.cpp) assembles the main window.
- [package_query_view.cpp](../src/ui/package_query/package_query_view.cpp) owns search controls and history.
- [package_table_view.cpp](../src/ui/package_table/package_table_view.cpp) owns the table and reports interactions.
- [package_selection_controller.cpp](../src/ui/window/package_selection_controller.cpp) coordinates selection.
- [package_details_view.cpp](../src/ui/details/package_details_view.cpp) owns details presentation.
- [package_details_controller.cpp](../src/ui/details/package_details_controller.cpp) loads and validates details.
- [pending_transaction_controller.cpp](../src/ui/transaction/pending_transaction_controller.cpp) handles marks.
- [window_action_availability.cpp](../src/ui/window/window_action_availability.cpp) sets control sensitivity.

[MainWindowUiState](../src/ui/common/widgets.hpp) holds the views and the component state needed for coordination.
Local view operations take the state they need rather than the entire window.
The table reports selection, activation, and context menu requests through callbacks supplied by the window.
Its status context reads the displayed query and pending actions without depending on the window state.

The shared state also supports selection restoration and asynchronous task lifetime.
It is not a second copy of package data.
See [shared widget state](ui.md#shared-widget-state) and [background work](ui.md#background-work-pattern)
before changing ownership or cancellation.

## Backend structure

The public API lives in `src/dnf_backend`.
Queries, details, history, and installed state have separate implementation files.
[BaseManager](../src/dnf_backend/base_manager.cpp) serializes access to the shared libdnf5 Base.
Controllers may use it for lifecycle operations such as generation checks and rebuilding or releasing the Base,
but must not perform libdnf5 queries directly.

See [Backend internals](backend.md) for metadata loading, cancellation, caching, and package identity rules.

## Transaction boundary

The transaction client in [src/dnf5daemon_client](../src/dnf5daemon_client) uses D-Bus to communicate with dnf5daemon.
The shared request and preview types live in [src/transaction](../src/transaction).

The user marks package actions, reviews the daemon-resolved preview, and confirms Apply.
Apply must use the same prepared daemon session that produced the preview.
If that session is no longer valid, a new preview is required.
Package service updates may require offline preparation instead of live Apply.

There is no custom privileged helper, local transaction apply path, or application-owned Polkit policy.
See [Transaction flow](transactions.md) for session lifetime, offline handling, and failed Apply recovery.

## Packaging

Meson owns the build and install rules; the Makefile provides common developer commands.
The Fedora RPM requires `dnf5daemon-server`.
Desktop metadata is in [packaging](../packaging).
See [Development](development.md) for build and packaging commands.

## Key terms

- NEVRA: name, epoch, version, release, and architecture; identifies an exact package build.
- EVR: epoch, version, and release; used for version comparisons.
- rpmdb: the local database of installed packages.
- Base: the libdnf5 object holding loaded repository and installed package state.
- GTask: the GLib helper for background work and completion on the initiating main context.

## Reading order

Start with the component relevant to your change.
[Contributing](contributing.md) points to the common starting files and tests.
Read the detailed backend or transaction documents when working across those boundaries;
there is no need to read every document before changing a view.
