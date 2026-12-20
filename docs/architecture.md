# **DNF UI** architecture

**DNF UI** is an unprivileged GTK 4 application for browsing packages and reviewing changes on DNF5 systems.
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

dnf5daemon owns transaction resolution, privileged package changes, repository configuration changes, repository key
handling, and Polkit authorization.
The UI must not apply package changes locally.

List Upgradable shows upgrades reported by dnf5daemon, with additional package information from libdnf5.
The Status column may show a newer version even when the daemon cannot upgrade to it.
See [query flow](backend.md#query-flow) for the rules.

## Startup

[main.cpp](../src/main.cpp) calls `app_run_dnfui`.
[app.cpp](../src/app.cpp) creates the GTK application and activates the main window.
It also starts backend warm up, periodic installed-state refresh, and a quiet upgrade count check.
They do not automatically reload the package table.
An installed-state change can clear a stale List Upgradable view.

## UI structure

The main window assembles components and connects their signals and callbacks.
Views own their local GTK behavior.
Controllers coordinate application actions and load data.

[main_window_layout.cpp](../src/ui/window/main_window_layout.cpp) assembles the main window.
[main_window.cpp](../src/ui/window/main_window.cpp) connects the components and handles window behavior.
See [UI internals](ui.md) for the source files that own individual controls and workflows.

[MainWindowUiState](../src/ui/common/widgets.hpp) holds the views and the component state needed for coordination.
Local view operations take the state they need rather than the entire window.
The table reports selection, activation, and context menu requests through callbacks supplied by the window.
Its status context reads the displayed query and pending actions without depending on the window state.

The shared state also supports selection restoration and asynchronous task lifetime.
It is not a second copy of package data.
See [shared widget state](ui.md#shared-widget-state) and [background work](ui.md#background-work-pattern) before
changing ownership or cancellation.

## Backend structure

The public API lives in `src/dnf_backend`.
Queries, details, history, and installed state have separate implementation files.
[BaseManager](../src/dnf_backend/base_manager.cpp) serializes access to the shared libdnf5 Base.
Controllers can check whether the Base has changed, rebuild it or release its memory.
They must use the backend API to query packages.

See [Backend internals](backend.md) for metadata loading, cancellation, caching, and package identity rules.

## Transaction boundary

The transaction client in [src/dnf5daemon_client](../src/dnf5daemon_client) uses D-Bus to communicate with dnf5daemon.
The shared request and preview types live in [src/transaction](../src/transaction).

The user marks package actions, reviews the daemon-resolved preview, and confirms Apply.
Apply uses the daemon session that produced the preview.
Updates to the daemon itself are prepared for reboot instead of being applied immediately.
See [Transaction flow](transactions.md) for session ownership, offline updates and failure recovery.

## Packaging

Meson defines the build and install rules.
The Makefile provides common developer commands.
The Fedora RPM requires `dnf5daemon-server`.
Desktop metadata is in [packaging](../packaging).
See [Development](development.md) for build and packaging commands.

## Key terms

| Term               | Meaning                                                                        |
| ------------------ | ------------------------------------------------------------------------------ |
| NEVRA              | Name, epoch, version, release and architecture of an exact package build       |
| EVR                | Epoch, version and release, used for version comparisons                       |
| rpmdb              | Local database of installed packages                                           |
| Base               | libdnf5 object holding repository and installed package state                  |
| Generation         | Number that changes when the Base is rebuilt, used to reject old query results |
| Installed snapshot | Cached record of installed packages                                            |
| GTask              | GLib helper for background work with completion in the initiating main context |

## Reading order

Start with the component relevant to your change.
[Contributing](contributing.md) points to the common starting files and tests.
Read the backend or transaction documents when working across those boundaries.
A view change rarely needs every reference.
