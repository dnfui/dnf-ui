# UI internals

This document explains how the GTK user interface is organized.

For source-backed GTK and GIO assumptions, see [External API assumptions](api-assumptions.md).

## Window construction

[main_window_layout.cpp](../src/ui/window/main_window_layout.cpp) assembles the main window,
including the panes, list and transaction buttons, package table container, and Pending Actions tab.
The search and details views build their own contents.
[main_window.cpp](../src/ui/window/main_window.cpp) creates the shared state, wires signals and callbacks,
registers keyboard shortcuts, and manages window size and pane positions.

[main_menu.cpp](../src/ui/window/main_menu.cpp) owns menu actions.
The DNF5 Command Reference is read-only; commands can be copied but are never executed.
Distribution release-upgrade instructions depend on the installed distribution.

Package queries and transaction execution belong in their controllers, not in window construction.

## Shared widget state

[widgets.hpp](../src/ui/common/widgets.hpp) groups state by responsibility:

- `PackageQueryView`: search controls, history, and status widgets.
- `PackageQueryState`: active list request, displayed query, reload selection, and Base release accounting.
- `PackageTableView`: table widgets, interaction callbacks, and read-only status context.
- `PackageResultsWidgets`: results pane, current selected NEVRA, and details view.
- `PackageDetailsView`: details widgets, file filtering and counts, and dependency links.
- `PackageDetailsRequestState`: request NEVRAs, loaded tab NEVRAs, and cancellables.
- `PendingTransactionWidgets`: pending action controls.
- `PendingTransactionState`: marks, selection availability, preview, Apply, and recovery state.
- `MainWindowState`: window-level state and startup indicators.

`MainWindowUiState` holds these components together.
Pass a component's own state when that is enough.
For example, the table can be populated independently,
and cancelling details requests requires only `PackageDetailsRequestState`.
Controllers still use the shared window where an action spans components.

View state must remain at a stable address while GTK callbacks reference it.
The table's displayed query and pending action references must also remain valid for that lifetime.
Do not copy the shared package table just to pass data between components.

## Controller files

### Package query controller

[package_query_view.cpp](../src/ui/package_query/package_query_view.cpp) builds the adaptive search row
and history sidebar, owns history terms and rows, updates search hints, and reads search options.

The query controller and its helpers are in [src/ui/package_query](../src/ui/package_query):

- [package_query_controller.cpp](../src/ui/package_query/package_query_controller.cpp): search and list callbacks,
  history replay, Clear List, and reload requests.
- [package_query_controls.cpp](../src/ui/package_query/package_query_controls.cpp):
  active request state, Stop handling, cancellation, and refresh completion.
- [package_query_tasks.cpp](../src/ui/package_query/package_query_tasks.cpp):
  background queries and result acceptance, including List Upgradable.
- [package_query_upgrade_indicator.cpp](../src/ui/package_query/package_query_upgrade_indicator.cpp):
  quiet daemon upgrade count checks, independent of the visible table.
- [package_query_cache.cpp](../src/ui/package_query/package_query_cache.cpp):
  bounded search result snapshots and invalidation.

The search modes are Packages (package names and optionally descriptions), Provides (RPM capabilities),
and Files (paths, filenames, and filename wildcards).
Files uses complete file-list metadata.
Description and Exact match apply only to Packages.
File requirements clicked in the Dependencies tab open Files search; other requirements open Provides search.

Latest only affects Search and List Packages, not the installed or daemon upgrade lists.
All-version views show exact NEVRAs, separating installed rows from update targets.
List Unneeded displays dependencies considered unnecessary by libdnf5; it does not remove them automatically.
Any marked removal still needs daemon preview and approval.
See [backend query flow](backend.md#query-flow)
and [pending actions](#pending-transaction-controller) for package identity rules.

The quiet upgrade count check runs at startup and after metadata refresh when conflicting work is idle.
It does not populate the table with new upgrade rows.
List Upgradable explicitly loads the full daemon result.
An installed-state change can invalidate and clear that view.
Search cache entries survive Base memory release but not explicit invalidation.
The generation and epoch rules are in [Base lifetime and search cache](backend.md#base-lifetime-and-search-cache).

### Repository refresh and configuration

[repository_refresh_controller.cpp](../src/ui/refresh/repository_refresh_controller.cpp) owns Refresh Repositories (F5).
It refreshes dnf5daemon metadata before rebuilding the libdnf5 Base.
Normal package views reload; a visible List Upgradable is cleared rather than showing stale daemon targets.
See [repository refresh](backend.md#repository-refresh).

[repository_view.cpp](../src/ui/repository/repository_view.cpp) owns the Repositories window (Ctrl+Shift+R),
including loading, pending checkbox changes, review, Apply, and updating the main package view.
Reload is disabled while changes are pending.
Apply rejects conflicting package work and cannot be cancelled or closed while it is running.

The worker uses [repository_apply_operation.cpp](../src/ui/repository/repository_apply_operation.cpp)
and [repository_apply_model.cpp](../src/ui/repository/repository_apply_model.cpp) to check current state,
plan only necessary writes, rebuild package data, and verify final state through a fresh daemon session.
Write, rebuild, and verification results stay separate: a matching final state must not hide a partial write failure,
and a failed rebuild must not skip verification.
[repository_apply_feedback.cpp](../src/ui/repository/repository_apply_feedback.cpp) formats the results
and metadata availability for the window.
These helpers can be tested without GTK or system changes.

### Action availability

[window_action_availability.cpp](../src/ui/window/window_action_availability.cpp)
sets the main window control sensitivity from the current query, repository refresh, preview, confirmation,
Apply, recovery, pending actions, and selection.
Transaction confirmation, package Apply, and repository Apply keep the main window insensitive
without locking other windows.
Controllers update their operation state and ask the window to update availability.
Finishing one operation cannot re-enable a control still blocked by another.
Query and refresh controllers retain their Stop labels; the transaction view retains the Apply label and pending list.
Selection availability is retained separately from temporary operation restrictions
so restoring controls does not require resolving the package again.
The transaction callbacks also reject repository refresh conflicts when invoked through the menu or shortcuts.

### Package selection

[src/ui/window/package_selection_controller.cpp](../src/ui/window/package_selection_controller.cpp)
coordinates selection changes.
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

[package_details_controller.cpp](../src/ui/details/package_details_controller.cpp) selects the package context,
starts workers, validates results, and passes data to the view.
Description and Details load on selection; Files, Dependencies, and Changelog load when their tabs are opened.
A result must still match the selected NEVRA, request NEVRA, and backend generation before it is displayed.
Upgrade rows can use different package IDs for installed details and the update changelog.
See [package details](backend.md#package-details) for version context and metadata rules.

[package_details_state.hpp](../src/ui/details/package_details_state.hpp) defines the details request state.
Its [implementation](../src/ui/details/package_details_state.cpp) provides separate operations to:

- Cancel active requests, without changing the worker completion count.
- Clear request IDs and selection-specific links, header, copy state, and status while retaining displayed text.
- Reset request IDs and replace the panel with empty-state messages.

The current selected NEVRA is separate because query reloads also use it to restore package rows.
Status is updated independently from fetched package information.
The controller shows the Description badge only when the table's Status column is hidden,
using the same resolved action rows as the buttons.

The view can be tested without the details controller.
The Pending Actions tab belongs to the window and transaction code, not to the details loader.

### Package table view

[package_table_view.cpp](../src/ui/package_table/package_table_view.cpp)
owns table population, selection, quick filtering, and status refresh.
Its callbacks report selection changes, row activation, and context menu requests to the main window
without calling application controllers directly.
Callback row arguments are valid only for the duration of the callback.

`PackageTableView` receives read-only references to the displayed query and pending actions
through `PackageTableStatusContext`.
Table replacement receives the NEVRA to restore.
The view, row model, and status helpers do not depend on `MainWindowUiState`.
Column menu callbacks update the details badge after changing Status column visibility.

Other table files in [src/ui/package_table](../src/ui/package_table):

- [package_table_columns.cpp](../src/ui/package_table/package_table_columns.cpp): column definitions, stable IDs,
  saved visibility, and migration from the old `package_table_columns` setting.
- [package_table_model.cpp](../src/ui/package_table/package_table_model.cpp): GTK row wrapper and display values.
- [package_table_sort.cpp](../src/ui/package_table/package_table_sort.cpp): cell text and sorting,
  including RPM version components and numeric size.
  Size describes the installed version on compact upgrade rows; missing size metadata leaves the cell blank.
- [package_table_status.cpp](../src/ui/package_table/package_table_status.cpp): status text and CSS classes.
- [package_table_upgrade_rows.cpp](../src/ui/package_table/package_table_upgrade_rows.cpp):
  daemon-backed rows with optional exact-NEVRA metadata,
  retaining the target and snapshot generation even without metadata.
- [package_table_export.cpp](../src/ui/package_table/package_table_export.cpp)
  and [package_table_export_csv.cpp](../src/ui/package_table/package_table_export_csv.cpp): export displayed rows,
  including CSV escaping and protection against spreadsheet formulas.

Column settings are stored as hidden column IDs in `dnfui.conf`.
Saving failures leave visibility unchanged.
The quick filter (typing with table focus or Ctrl+Shift+F) matches names and summaries without a backend query.
Escape or closing the filter restores the full list; loading a new list clears the filter.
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
Filters apply when submitted, not while typing.
Package-name Exact match uses the complete name.
The backend filters across all history and retains matching rows and scan position for later pages;
see [transaction history](backend.md#transaction-history).

[transaction_history_filters.cpp](../src/ui/history/transaction_history_filters.cpp) trims search text
and validates local date ranges in YYYY-MM-DD format, including the entire end date.
Starting package Apply invalidates the history query and disables its controls until Apply finishes.
History remains usable during transaction review and can be closed during Apply.
Ctrl+F focuses the Package name field in the history window; Ctrl+W closes that window.
It cannot replay or undo transactions.

### Pending transaction controller

[pending_transaction_controller.cpp](../src/ui/transaction/pending_transaction_controller.cpp)
handles marking, unmarking, clearing, and bulk marking.
Changes use one refresh sequence: invalidate the prepared preview, rebuild the Pending tab, refresh table statuses,
and refresh selected package actions without reloading details.

[pending_transaction_action_rows.cpp](../src/ui/transaction/pending_transaction_action_rows.cpp) resolves action targets
and availability and modifies the pending action list.
Buttons, context menus, row activation, and status rendering use the same rules.
These helpers must not run libdnf5 queries on the GTK thread.

- Compact upgrade rows can represent an installed NEVRA and a distinct available update NEVRA.
  Remove and Reinstall use the installed counterpart; exact available rows do not remove or reinstall another version.
- Upgrade normally sends a name and architecture spec, retaining the available NEVRA for display.
  A daemon upgrade across architectures uses a name-only spec when no installed counterpart has the target architecture.
  Ordinary multilib upgrades remain architecture-specific.
- Local repository rows can be marked for upgrade only when they represent the newest available candidate.
  List Upgradable uses the daemon-selected targets.
  Older available versions can be marked for exact downgrade.
  Mark Listed Upgrades excludes downgradeable and intermediate newer rows.
- Reinstall requires the exact installed NEVRA to be available from an enabled repository.
- Conflicting install-side marks replace each other.
  Exact install-only versions can coexist, and reopening such a pending install must preserve its meaning.
  Remove and Reinstall target exact installed versions.

[PendingAction](../src/transaction/pending_action.hpp) separates display identity from the transaction spec.
[pending_transaction_request.cpp](../src/ui/transaction/pending_transaction_request.cpp)
builds and validates the daemon request.
See [Transaction flow](transactions.md) for the privilege boundary and request lifecycle.

[pending_transaction_view.cpp](../src/ui/transaction/pending_transaction_view.cpp) renders the Pending tab,
jump buttons, and Apply label and count.
[pending_transaction_buttons.cpp](../src/ui/transaction/pending_transaction_buttons.cpp)
renders the selected package action labels and icons.
Control sensitivity belongs to action availability, not the view.

[pending_transaction_apply.cpp](../src/ui/transaction/pending_transaction_apply.cpp) handles preview, approval, Apply,
prepared updates, and package refresh and recovery.
Online success and offline preparation success share pending-action cleanup.
Failed live Apply and failed offline preparation retain their distinct recovery rules documented
in [Apply](transactions.md#apply) and [Updating the package service](transactions.md#updating-the-package-service).

### Transaction progress

[transaction_dialogs.cpp](../src/ui/transaction/transaction_dialogs.cpp)
builds the confirmation and preview error dialogs.
[transaction_key_dialog.cpp](../src/ui/transaction/transaction_key_dialog.cpp) handles signing key prompts.
[transaction_progress.cpp](../src/ui/transaction/transaction_progress.cpp)
owns the progress window, including Apply failures.
The progress state must outlive queued GTK callbacks.
Downloads use activity mode; verification, preparation, and RPM processing use phase-specific daemon counts.
The bar is not an overall transaction percentage.
The main window cannot close during Apply.

## Background work pattern

1. Capture the request on the GTK thread.
2. Create a cancellable GTask and run slow backend work on a worker.
3. Accept the result on the GTK thread only if the request, window, and backend generation are still valid.
4. Update the appropriate view.

[widgets.cpp](../src/ui/common/widgets.cpp) provides shared task and spinner helpers.
`widgets_task_new_for_main_window_ui_state` keeps the shared window state alive until completion.
That does not keep destroyed GTK widgets usable:
`widgets_task_should_skip_completion` rejects destroyed windows and cancelled tasks.
Keep these checks before accessing widgets.

Cancellation is cooperative.
Cancelling a details request releases the controller's cancellable reference,
but the worker may still be running.
`PackageQueryState::active_details_requests` counts workers until their completion callbacks, including cancelled ones.
Clear List may release the cached Base only after both package list and details workers have finished.

Stop can interrupt waiting for shared Base access.
Repository refresh also cancels the daemon refresh and subsequent Base reload.
Not every D-Bus or libdnf5 call can stop immediately.
See [GTK and GIO background work](api-assumptions.md#gtk-and-gio-background-work) for the API guarantees.

## Refresh rules

Refreshing repositories or applying a transaction can change package metadata.

When that happens, the UI should:

- clear cached package search results
- refresh or republish the installed-package snapshot
- reload the current package view, or clear List Upgradable so stale upgrade rows are not left visible
- keep pending action state consistent with the visible rows

See [Backend internals](backend.md) and [Transaction flow](transactions.md) for the full invalidation rules.
