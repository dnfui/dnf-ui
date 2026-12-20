# UI internals

This document explains how the GTK user interface is organized.

See [External API assumptions](api-assumptions.md#gtk-and-gio-background-work) for the GTK and GIO API rules.

## Window construction

[main_window_layout.cpp](../src/ui/window/main_window_layout.cpp) assembles the main window, including the panes, list
and transaction buttons, package table container, and transaction footer.
The search and details views build their own contents.
[main_window.cpp](../src/ui/window/main_window.cpp) creates the shared state, wires signals and callbacks, registers
keyboard shortcuts, and manages window size and pane positions.

[main_menu.cpp](../src/ui/window/main_menu.cpp) owns menu actions.
Open Help → Shortcuts to see keyboard shortcuts without leaving the current view.
The DNF5 Command Reference is read-only.
Commands can be copied but are never executed.
Distribution release-upgrade instructions depend on the installed distribution.

Package queries and transaction execution belong in their controllers, not in window construction.

## Shared widget state

[widgets.hpp](../src/ui/common/widgets.hpp) groups state by responsibility.

| State                        | What it holds                                                           |
| ---------------------------- | ----------------------------------------------------------------------- |
| `PackageQueryView`           | Search controls, history and status widgets                             |
| `PackageQueryState`          | Active request, displayed query, saved selection and Base release state |
| `PackageTableView`           | Table widgets, interaction callbacks and status context                 |
| `PackageResultsWidgets`      | Results pane, selected NEVRA and details view                           |
| `PackageDetailsView`         | Details widgets, file filtering, counts and dependency links            |
| `PackageDetailsRequestState` | Request NEVRAs, loaded tab NEVRAs and cancellables                      |
| `PendingTransactionWidgets`  | Pending action controls                                                 |
| `PendingTransactionState`    | Marks, selection availability, preview, Apply and recovery              |
| `MainWindowState`            | Window state and startup indicators                                     |

`MainWindowUiState` holds these components together.
Pass a component's own state when that is enough.
For example, the table can be populated independently, and cancelling details requests requires only
`PackageDetailsRequestState`.
Controllers still use the shared window where an action spans components.

View state must remain at a stable address while GTK callbacks reference it.
The table's displayed query and pending action references must also remain valid for that lifetime.
Do not copy the shared package table just to pass data between components.

## Controller files

### Package query controller

[package_query_view.cpp](../src/ui/package_query/package_query_view.cpp) builds the adaptive search row and history
sidebar, owns history terms and rows, updates search hints, and reads search options.

The query code lives in [src/ui/package_query](../src/ui/package_query).

| File                                  | Responsibility                                                   |
| ------------------------------------- | ---------------------------------------------------------------- |
| `package_query_controller.cpp`        | Search, list, history replay, Clear List and reload callbacks    |
| `package_query_controls.cpp`          | Active request, Stop button, cancellation and refresh completion |
| `package_query_tasks.cpp`             | Worker startup, queries and result handling                      |
| `package_query_upgrade_indicator.cpp` | Background daemon upgrade count checks                           |
| `package_query_cache.cpp`             | Cached search results                                            |

When the user presses Search, the controller reads the search options and checks the search cache.
If a query is needed, the task code registers the request so the controls can show Stop, then starts the worker.
The worker queries the backend and returns package rows.
The completion function checks whether the result is still current, then fills the table and
restores any saved selection.
The table reports selection changes to the selection controller, which loads details and updates the package actions.
The toolbar offers the selected package's install, upgrade, or downgrade action when available.
For a removable installed package without one of those actions, it offers Mark for Removal instead.

The search modes are Packages (package names and optionally descriptions), Provides (RPM capabilities), and Files
(paths, filenames, and filename wildcards).
Files uses complete file-list metadata.
Description and Exact match apply only to Packages.
Clicking a file requirement in Dependencies opens Files search.
Other requirements open Provides search.

Pending displays the exact marked package identities in the main table, even when package metadata is unavailable.
The Pending button shows the number of marked actions when there are pending changes.
Double-click a pending row or use its Unmark action to remove the mark and row without a backend query.
Ctrl+Shift+L clears all pending package marks, like the Clear button. Ctrl+L only clears the displayed list.
Latest only affects Search and List Packages, not the installed, pending or daemon upgrade lists.
All-version views show exact NEVRAs, separating installed rows from update targets.
List Unneeded displays dependencies that libdnf5 considers unnecessary, without removing them.
See [backend query flow](backend.md#query-flow) and [pending actions](#pending-transaction-controller) for the rules.

The upgrade count check runs at startup and after metadata refresh when no conflicting work is running.
It updates the button count without loading the table.
List Upgradable loads the full daemon result when requested.
An installed-state change can clear that view.
See [Base lifetime and search cache](backend.md#base-lifetime-and-search-cache) for cache invalidation.

### Repository refresh and configuration

[repository_refresh_controller.cpp](../src/ui/refresh/repository_refresh_controller.cpp) owns Refresh Repositories (F5).
It refreshes dnf5daemon metadata before rebuilding the libdnf5 Base.
See [repository refresh](backend.md#repository-refresh) for the refresh order and how the table is updated.

[repository_view.cpp](../src/ui/repository/repository_view.cpp) owns the Repositories window (Ctrl+Shift+R), including
loading, pending checkbox changes, review, Apply, and updating the main package view.
Reload List reads the configured repositories without refreshing package metadata.
It is disabled while changes are pending.
Review Changes opens a confirmation before Apply writes the settings.
Closing Repositories or quitting DNF UI asks before discarding pending repository changes.
Apply rejects conflicting package work and cannot be cancelled or closed while it is running.

The worker checks current repository settings and changes only those that need updating.
It rebuilds package data and verifies the final settings through a new daemon session.
These steps are handled by `repository_apply_operation.cpp` and `repository_apply_model.cpp` in the same directory.
A matching final state must not hide a failed write, and a failed rebuild must not skip verification.
[repository_apply_feedback.cpp](../src/ui/repository/repository_apply_feedback.cpp) formats the results and metadata
availability for the window.
These helpers can be tested without GTK or system changes.

### Action availability

[window_action_availability.cpp](../src/ui/window/window_action_availability.cpp) decides which main window controls are
enabled based on selection, pending actions and ongoing operations.
Transaction confirmation, package Apply, and repository Apply keep the main window insensitive
without locking other windows.
Controllers update their operation state and ask the window to update availability.
Finishing one operation cannot re-enable a control still blocked by another.
Query and refresh controllers own their Stop labels.
The transaction view owns the pending count, Apply label and synchronization of the Pending table.
The window remembers which actions the selection allows, even while an operation temporarily disables the controls.
The transaction callbacks also reject repository refresh conflicts when invoked through the menu or shortcuts.

### Package selection

[src/ui/window/package_selection_controller.cpp](../src/ui/window/package_selection_controller.cpp) coordinates
selection changes.
It resolves the installed package once for the details load and the selected package actions.
The transaction buttons and the details Status badge use the same resolved action rows.
Refreshing the actions updates both without reloading package details.
With no matching selection, the badge is hidden and the buttons are disabled.
Button rendering lives in [pending_transaction_buttons.cpp](../src/ui/transaction/pending_transaction_buttons.cpp).

### Package details view and controller

[package_details_view.cpp](../src/ui/details/package_details_view.cpp) builds the panel and owns local GTK behavior.
Its operations accept package information, file paths, dependency text and links, or messages.
The view renders `PackageInfoPresentation`, including website links and Copy Description availability.
It also manages file filtering and counts, and dependency link highlighting and clicks.
The main window supplies the callbacks to check search availability and start a requirement search.
RPM feature requirements such as `rpmlib(...)` have no package provider and remain plain text.

[package_details_controller.cpp](../src/ui/details/package_details_controller.cpp) selects the package context, starts
workers, validates results, and passes data to the view.
Description and Details load on selection.
Files, Dependencies and Changelog load when their tabs are opened.
A result must still match the selected NEVRA, request NEVRA, and backend generation before it is displayed.
Upgrade rows can use different package IDs for installed details and the update changelog.
See [package details](backend.md#package-details) for version context and metadata rules.

[package_details_state.hpp](../src/ui/details/package_details_state.hpp) defines the details request state.
Its [implementation](../src/ui/details/package_details_state.cpp) distinguishes three operations.
Cancelling requests does not reduce the worker count.
A worker is counted until its completion callback.
Clearing selection removes request IDs, links, header, copy state and status but keeps the displayed text.
Resetting the panel also replaces the text with empty-state messages.

The current selected NEVRA is separate because query reloads also use it to restore package rows.
Status is updated independently from fetched package information.
The controller shows the Description badge only when the table's Status column is hidden, using the same
resolved action rows as the buttons.

The view can be tested without the details controller.

### Package table view

[package_table_view.cpp](../src/ui/package_table/package_table_view.cpp) owns table population, selection, quick
filtering, and status refresh.
Its callbacks report selection changes, row activation, and context menu requests to the main window without calling
application controllers directly.
Callback row arguments are valid only for the duration of the callback.

`PackageTableView` receives read-only references to the displayed query and pending actions through
`PackageTableStatusContext`.
Table replacement receives the NEVRA to restore.
The view, row model, and status helpers do not depend on `MainWindowUiState`.
Column menu callbacks update the details badge after changing Status column visibility.

Other files in [src/ui/package_table](../src/ui/package_table):

| File                             | Responsibility                                                        |
| -------------------------------- | --------------------------------------------------------------------- |
| `package_table_columns.cpp`      | Column definitions, stable IDs, visibility and old settings migration |
| `package_table_model.cpp`        | GTK row objects and display values                                    |
| `package_table_sort.cpp`         | Cell text, RPM version sorting and numeric size sorting               |
| `package_table_status.cpp`       | Status text and CSS classes                                           |
| `package_table_upgrade_rows.cpp` | Rows with daemon targets, generation and optional matching metadata   |
| `package_table_export.cpp`       | Export displayed rows                                                 |
| `package_table_export_csv.cpp`   | CSV escaping and protection against spreadsheet formulas              |

Size describes the installed version on compact upgrade rows.
Missing size metadata leaves the cell blank.

The default table shows status, package, version, available update, architecture, and summary.
Use Columns to show release, update release, repository, or size.
Existing column selections are kept as hidden column IDs in `dnfui.conf`.
Saving failures leave visibility unchanged.
The quick filter (typing with table focus or Ctrl+Shift+F) matches names and summaries without a backend query.
Escape or closing the filter restores the full list.
Loading a new list clears the filter.
The row count shows matching and total rows.
Bulk marking and CSV export use only displayed rows and wait for filtering to finish.
Ctrl+A marks upgrades in List Upgradable or removals in List Unneeded.

The main window wires right-click actions to
[pending_transaction_context_menu.cpp](../src/ui/transaction/pending_transaction_context_menu.cpp).
The transaction controller chooses the default action on row activation.

### Transaction history

[transaction_history_view.cpp](../src/ui/history/transaction_history_view.cpp) owns the read-only History window.
It loads backend values on a worker and shows 100 package changes per page, with navigation and query timing.
It avoids a full scan for a total page count.
Jumping past the end keeps the current page visible.
Filters apply when submitted, not while typing.
Reset filters clears all filters and returns to the newest changes.
Package-name Exact match uses the complete name.
The backend filters across all history and retains matching rows and scan position for later pages.
See [transaction history](backend.md#transaction-history).

[transaction_history_filters.cpp](../src/ui/history/transaction_history_filters.cpp) trims search text and validates
local date ranges in YYYY-MM-DD format, including the entire end date.
Starting package Apply invalidates the history query and disables its controls until Apply finishes.
History remains usable during transaction review and can be closed during Apply.
Ctrl+F focuses the Package name field in the history window.
Ctrl+W closes that window.
It cannot replay or undo transactions.

### Pending transaction controller

[pending_transaction_controller.cpp](../src/ui/transaction/pending_transaction_controller.cpp) handles marking,
unmarking, clearing, and bulk marking.
Changes invalidate the prepared preview, update the pending count and refresh selected package actions.
In the Pending view, remove unmarked rows from the table.
In other views, refresh status badges.

[pending_transaction_action_rows.cpp](../src/ui/transaction/pending_transaction_action_rows.cpp) resolves action targets
and availability and modifies the pending action list.
Buttons, context menus, row activation, and status rendering use the same rules.
These helpers must not run libdnf5 queries on the GTK thread.

A compact row can show an installed version and an available update together.
The action resolver decides which exact package each action refers to, so removal and
reinstall do not target the update.
See [Request model](transactions.md#request-model) for the package identity and conflicting mark rules.

[PendingAction](../src/transaction/pending_action.hpp) separates display identity from the transaction spec.
[pending_transaction_request.cpp](../src/ui/transaction/pending_transaction_request.cpp) builds and
validates the daemon request.
See [Transaction flow](transactions.md) for the privilege boundary and request lifecycle.

[pending_transaction_view.cpp](../src/ui/transaction/pending_transaction_view.cpp) synchronizes the Pending table
and footer with the pending actions.
[pending_transaction_buttons.cpp](../src/ui/transaction/pending_transaction_buttons.cpp) renders the selected package
action labels and icons and supplies the install action label to the context menu.
Control sensitivity belongs to action availability, not the view.

[pending_transaction_apply.cpp](../src/ui/transaction/pending_transaction_apply.cpp) handles preview, approval, Apply,
prepared updates, and package refresh and recovery.
Preview and Apply each have a startup function, a worker function and a completion function.
See [Transaction flow](transactions.md#gui-flow) to follow these functions and their recovery paths.

### Transaction progress

[transaction_dialogs.cpp](../src/ui/transaction/transaction_dialogs.cpp) builds the
confirmation and preview error dialogs.
[transaction_key_dialog.cpp](../src/ui/transaction/transaction_key_dialog.cpp) handles signing key prompts.
[transaction_progress.cpp](../src/ui/transaction/transaction_progress.cpp) owns the progress
window, including Apply failures.
The progress state must outlive queued GTK callbacks.
Downloads use activity mode.
Verification, preparation and RPM processing use daemon counts for each phase.
The bar is not an overall transaction percentage.
The main window cannot close during Apply.

## Background work pattern

1. Capture the request on the GTK thread.
2. Create a cancellable GTask and run slow backend work on a worker.
3. Accept the result on the GTK thread only if the request, window, and backend generation are still valid.
4. Update the appropriate view.

[widgets.cpp](../src/ui/common/widgets.cpp) provides shared task and spinner helpers.
`widgets_task_new_for_main_window_ui_state` keeps the shared window state alive until completion.
That does not keep destroyed GTK widgets usable: `widgets_task_should_skip_completion` rejects destroyed
windows and cancelled tasks.
Keep these checks before accessing widgets.

Cancellation is cooperative.
Cancelling a details request releases the controller's cancellable reference, but the worker may still be running.
`PackageQueryState::active_details_requests` counts workers until their completion callbacks, including cancelled ones.
Clear List may release the cached Base only after both package list and details workers have finished.

Stop can interrupt waiting for shared Base access.
Repository refresh also cancels the daemon refresh and subsequent Base reload.
Not every D-Bus or libdnf5 call can stop immediately.
See [GTK and GIO background work](api-assumptions.md#gtk-and-gio-background-work) for the API guarantees.

## Refresh rules

Repository refresh and live Apply can change the package information used by the UI.
Clear cached search results, update the installed snapshot and refresh the visible rows as appropriate.
Pending marks must remain consistent with the displayed packages.
See [repository refresh](backend.md#repository-refresh) and [Apply](transactions.md#apply) for the specific rules.
