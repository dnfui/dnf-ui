# UI internals

This document explains how the GTK user interface is organized.

For source-backed GTK and GIO assumptions, see [External API assumptions](api-assumptions.md).

## Main idea

`main_window_layout.cpp` assembles the window. `main_window.cpp` creates shared widget state and connects
application behavior. The package details view builds its own widgets and handles local GTK signals.

The shared widget state lives in [src/ui/common/widgets.hpp](../src/ui/common/widgets.hpp).
Controller files receive a `MainWindowUiState` pointer and use it to update the parts of the window they own.

This keeps widget construction, package query behavior, package details, repository refresh behavior,
and pending transaction behavior in separate files.

The UI source tree is grouped by the part of the window it owns:

- `src/ui/window` for the main window, layout, and menu
- `src/ui/package_query` for search, package listing, query cache, and Stop handling
- `src/ui/package_table` for the package table model, columns, status, sorting, and context menu
- `src/ui/details` for the package details panel
- `src/ui/history` for transaction history browsing and filter validation
- `src/ui/transaction` for marked actions, preview, apply, review dialogs, and progress
- `src/ui/refresh` for manual repository refresh
- `src/ui/repository` for the repository list and enabled-state changes
- `src/ui/common` for shared widget state and small GTK helpers

## Window construction

[src/ui/window/main_window.cpp](../src/ui/window/main_window.cpp) creates the main window.
[src/ui/window/main_window_layout.cpp](../src/ui/window/main_window_layout.cpp) builds the GTK widget tree
used by that window.

The layout file is responsible for:

- creating the top menu
- creating search and list buttons
- creating the package table
- placing the package details panel
- creating the pending actions tab
- creating transaction action buttons

The main window file is responsible for:

- connecting GTK signals to controller callbacks
- saving window size and pane positions

The top menu actions live in [main_menu.cpp](../src/ui/window/main_menu.cpp).
Help > DNF5 Command Reference opens a read-only application window like History and Repositories.
Commands can be selected and copied, but the reference never runs them. The window can be maximized
using the normal window controls.
The distribution release-upgrade section lists DNF5 commands. Their availability and suitability depend on
the installed distribution, so users should follow its release-upgrade instructions.

It should not contain package query logic or transaction apply logic.
Those belong in the controller files.

## Shared widget state

[src/ui/common/widgets.hpp](../src/ui/common/widgets.hpp) groups the widget pointers into smaller structs:

- `PackageQueryView` for search controls and status
- `PackageTableView` for package table widgets and callbacks
- `PackageResultsWidgets` for the results pane and current selection
- `PackageDetailsRequestState` for details request IDs, loaded tab IDs, and cancellables
- `PackageDetailsView` for the details panel widgets and local file count
- `PendingTransactionWidgets` for pending action controls
- `PendingTransactionState` for marked actions and preview state
- `MainWindowState` for window-level state
- `MainWindowUiState` as the top-level shared state passed to controllers

This state is not meant to hide ownership. It is a practical place to store GTK pointers that several controllers need.

## Controller files

### Package query controller

[package_query_view.cpp](../src/ui/package_query/package_query_view.cpp) builds the adaptive search row and
history sidebar, handles search hints and the clear icon, and reads search options. The view owns the search
history terms and rows. The controller handles submitted searches, and the window controls action availability.

[src/ui/package_query/package_query_controller.cpp](../src/ui/package_query/package_query_controller.cpp)
handles the public GTK callbacks for package list workflows:

- list installed packages
- list unneeded installed dependencies from the Package menu
- browse available and installed packages together
- list installed packages that have available updates
- search packages
- restore a search from history
- clear the package list
- reload the current view after package state changes

The supporting package query files keep the slower and more stateful parts out
of the public callback file:

- [src/ui/package_query/package_query_controls.cpp](../src/ui/package_query/package_query_controls.cpp)
  handles active request state, Stop button handling, cancellation, and refresh completion.
- [src/ui/package_query/package_query_tasks.cpp](../src/ui/package_query/package_query_tasks.cpp) contains the
  `GTask` workers and completion handlers for package queries, including List Upgradable.
- [src/ui/package_query/package_query_upgrade_indicator.cpp](../src/ui/package_query/package_query_upgrade_indicator.cpp)
  handles the quiet upgrade-count refresh independently of the visible package list.
- [package_query_controller_internal.hpp](../src/ui/package_query/package_query_controller_internal.hpp)
  declares the shared functions used by those files.

Long-running package queries run on worker threads through `GTask`. Completion callbacks run on the GTK thread
before they update widgets.

The search-mode selector offers **Packages**, **Provides**, and **Files**.
Provides matches RPM capabilities such as `pkgconfig(openssl)` and versioned requirements.
Files matches absolute paths such as `/usr/bin/bash`, filenames such as `zshrc`, and filename wildcards.
File searches use complete file-list metadata so uninstalled packages are not missed.
Matches come from installed packages and enabled repositories and use the existing package table, details,
and transaction actions. Description and Exact match apply only to Packages.
File requirements linked from the Dependencies tab open Files search. Other requirements open Provides search.
All three modes share the same cancellation and view refresh behavior.

The Latest only checkbox is enabled by default. It keeps Search and List Packages in the compact
one-row-per-package view. When disabled, those two queries show exact package versions. Older repository
versions can then be inspected and marked for downgrade. Intermediate newer versions remain visible for
inspection, but only the newest available version can be marked for upgrade. All-version views use separate
Status labels for the installed row and the available update row. This keeps the rows from looking like the
same action target. List Installed, List Unneeded, and List Upgradable do not use this checkbox.

Package > List Unneeded shows installed dependencies that libdnf5 considers no longer required by
user-installed packages. It uses the usual package table and removal marking, without automatically
removing packages. The List Installed button acts as Stop while this view loads. The selected removal
still requires the regular dnf5daemon preview and confirmation.

The bottom bar shows the visible row count on the left and the last completed package query time on the right.
When the package table has focus, typing opens a temporary filter in its bottom-right corner. Ctrl+Shift+F
also opens it directly. The filter matches package names and summaries without running a new backend search.
Escape or the close button clears it and restores the full list. The count shows matching and total rows while
filtering. Mark Listed Upgrades, Ctrl+A bulk marking, and package export use the filtered rows, not hidden
results. These actions require filtering to finish before they can run. Loading a new package list clears
the filter. With the package table focused, Ctrl+A marks displayed upgrades in List Upgradable or displayed
packages for removal in List Unneeded. These removal marks still require transaction preview and approval.

After startup, DNF UI quietly checks dnf5daemon's read-only upgrade target list. When that check succeeds, the
List Upgradable button shows the current number of daemon-reported upgrades. The count check defers while a
package list, repository refresh, or transaction preview/apply is busy. It does not load package metadata.
Pressing the button still loads the full table. After Refresh Repositories completes with live metadata,
DNF UI refreshes that count quietly again.

Search result caching uses this file:
[src/ui/package_query/package_query_cache.cpp](../src/ui/package_query/package_query_cache.cpp). The cache is
tied to the current backend Base generation and a cache epoch kept by the query cache layer. Repository
refreshes, transaction follow-up refreshes, and installed-state refreshes clear cached search rows and advance
that epoch, so older search workers cannot repopulate the cache with rows the UI has already invalidated.
Dropping the cached Base to save memory does not invalidate search rows by itself.
All-version searches are not stored in this cache because they can be much larger than the normal compact result.

[src/ui/refresh/repository_refresh_controller.cpp](../src/ui/refresh/repository_refresh_controller.cpp) owns
the Refresh Repositories button workflow. It refreshes dnf5daemon metadata, rebuilds the libdnf5 Base, updates
the lower-right progress text, and clears stale upgradable rows after repository metadata changes.
The same workflow can be started with F5.

`View -> Repositories...` or Ctrl+Shift+R opens the repository window in
[repository_view.cpp](../src/ui/repository/repository_view.cpp). It loads repository IDs, names, and enabled
states on a worker thread. Checkbox changes stay pending until Apply and can be cleared. Reload is disabled
while changes are pending. A review dialog lists what will be enabled or disabled.

Apply waits for package queries, repository refresh, and transaction preview or apply to finish. It checks
the current daemon repository state and sends only changes still needed. It cannot be cancelled once it starts,
and the window stays open until it finishes. After the writes, DNF UI rebuilds package data and checks the
final repository state through a fresh daemon session. The UI reports whether the rebuild used live metadata,
cached metadata, or installed packages only.

The worker calls [repository_apply_operation.cpp](../src/ui/repository/repository_apply_operation.cpp).
It uses the [repository apply model](../src/ui/repository/repository_apply_model.cpp) to plan and classify changes.
It returns plain results without using GTK and reports the write, rebuild, and verification results separately.
A failed rebuild does not skip verification, and a matching final state does not hide a failed or partial write.
The window owns task and widget lifetimes, confirmation, and package-view updates.
[repository_apply_feedback.cpp](../src/ui/repository/repository_apply_feedback.cpp) turns the results into
status messages and colors without GTK dependencies.

Tests can replace repository listing, writes, and backend rebuilding. The normal operation uses dnf5daemon and
BaseManager. Tests run without GTK windows, daemon access, or system repository changes.

### Action availability

[window_action_availability.cpp](../src/ui/window/window_action_availability.cpp) sets the main window control
sensitivity from the current query, repository refresh, preview, confirmation, Apply, recovery, pending actions,
and selection. Transaction confirmation, package Apply, and repository Apply keep the main window insensitive
without locking other windows.
Controllers update their operation state and ask the window to update availability. Finishing one operation
cannot re-enable a control still blocked by another. Query and refresh controllers retain their Stop labels;
the transaction view retains the Apply label and pending list. Selection availability is retained separately
from temporary operation restrictions so restoring controls does not require resolving the package again.
The transaction callbacks also reject repository refresh conflicts when invoked through the menu or shortcuts.

### Package selection

[src/ui/window/package_selection_controller.cpp](../src/ui/window/package_selection_controller.cpp) coordinates
selection changes. It resolves the installed package once for the details load and the selected package actions.
The transaction buttons and the details Status badge use the same resolved action rows. Refreshing the actions
updates both without reloading package details. With no matching selection, the badge is hidden and the buttons
are disabled. Button rendering lives in
[pending_transaction_buttons.cpp](../src/ui/transaction/pending_transaction_buttons.cpp).

### Package details view and controller

[src/ui/details/package_details_view.cpp](../src/ui/details/package_details_view.cpp) builds the panel, handles
file filtering and counts, and copies descriptions and file paths. The view renders `PackageInfoPresentation`
as the description header, description, metadata, and website link, and updates Copy Description availability.
Loading and error messages replace the text in both information tabs. Clearing the selection hides the header
and disables copying without replacing that text. The controller still decides whether the Status badge is shown.
The controller passes file paths or status messages to the view, which updates the file model, count, and filter
together. The Dependencies tab owns its link tags and click handling. The main window supplies the callbacks
for opening a requirement search.
It also places the panel and connects the tab change to the controller. The pending actions tab still belongs
to the window layout.

[src/ui/details/package_details_controller.cpp](../src/ui/details/package_details_controller.cpp) updates the
details pane for the selected package. Its request state and reset operations live in
[package_details_state.hpp](../src/ui/details/package_details_state.hpp) and the matching source file.
Cancelling requests releases the controller's cancellable references, but the query state counts workers until
completion. The current selection stays separate because queries also use it to restore package rows.

It updates:

- selected package status
- package name, summary, and details text
- installed file list, loaded only when the Files tab is opened
- dependencies, loaded only when the Dependencies tab is opened
- changelog, loaded only when the Changelog tab is opened

Details are loaded in the background. Selecting a package loads the Description and Details tabs. Files,
dependencies, and changelog data are loaded when their tabs are opened. The controller records the selected
NEVRA and backend generation when each task starts. If the selected package or backend generation changes,
the old result is ignored. Changelog loading can require extra repository metadata for available packages, so it
remains separate from the normal details load. Rows with an upgrade target keep a separate changelog target so
the Changelog tab can show the update package while Description, Details, Files, and Dependencies still use the
installed package context. When the Status column is hidden, the Description tab keeps Status as a live badge
outside the fetched package metadata text, so pending transaction changes do not leave stale Status text in the
details panel.
Single-clicking an underlined Requires entry in the Dependencies tab searches for packages that provide it.
RPM feature requirements such as `rpmlib(...)` remain plain text because they have no package provider.
The Description tab shows the package name and summary above the scrollable long description. Copy Description
copies all three. The Details tab shows the package metadata without a fixed header or copy button. The backend
supplies the description and metadata separately, so the UI does not parse translated labels from the details text.

### Package table view

[src/ui/package_table/package_table_view.cpp](../src/ui/package_table/package_table_view.cpp) builds the
package table, including column setup, selection, and status refresh. The main window supplies callbacks for
selection changes, row activation, and context menu requests. The table selects rows and reports interactions
without calling the selection or transaction controllers. Column menu callbacks refresh the details badge after
successfully changing column visibility. The table owns its widget handles and receives read-only references to
the displayed query and pending actions through its status context. Replacing rows also receives the requested
selection to restore. The table view, row model, and status helpers do not depend on MainWindowUiState.

The table columns can be shown or hidden from `View -> Columns`, and the same menu can restore the default
column set. The setting is stored in `dnfui.conf` as `package_table_hidden_columns`, using stable column ids
so new default-visible columns can be added without hiding them for existing users. Older
`package_table_columns` settings are migrated when they are read. If saving a column change or restoring defaults
fails, the app reports the error and keeps the previous column visibility.

`File -> Export Package List...` or Ctrl+E writes the currently visible package table rows to a CSV file. It
exports the table model that is already shown to the user instead of running another backend query. CSV fields
that could be read as spreadsheet formulas are prefixed before normal CSV escaping.

[src/ui/package_table/package_table_columns.cpp](../src/ui/package_table/package_table_columns.cpp) owns the
package table column definitions, stable column ids, saved visibility settings, and config migration.

[src/ui/package_table/package_table_model.cpp](../src/ui/package_table/package_table_model.cpp) contains the
GTK object wrapper used to store package rows and their table display values.

[src/ui/package_table/package_table_upgrade_rows.cpp](../src/ui/package_table/package_table_upgrade_rows.cpp)
builds plain List Upgradable rows from a daemon snapshot and optional metadata matched by exact NEVRA.
Missing metadata leaves a basic daemon row visible, and unrelated metadata cannot add upgrades. Each row
retains its daemon target and snapshot generation independently of the display metadata. The query controller
still owns loading, cancellation, snapshot publication, and the READY check before calling the row builder.

[src/ui/package_table/package_table_sort.cpp](../src/ui/package_table/package_table_sort.cpp) contains package
table cell text lookup and sorting rules. Version columns sort by stored RPM epoch and version.
Release columns sort by stored RPM release text. The Size column shows the package's expected installed
size, using the same libdnf5 metadata as the Details tab. The column sorts by bytes rather than formatted
size text. For rows showing an installed version alongside an update, Size describes the installed version.
When package size metadata is unavailable, the Size cell is blank.

[src/ui/package_table/package_table_export.cpp](../src/ui/package_table/package_table_export.cpp) exports the
current table rows to CSV.
[src/ui/package_table/package_table_export_csv.cpp](../src/ui/package_table/package_table_export_csv.cpp)
formats the CSV text, including spreadsheet formula protection, and is tested without opening a GTK file dialog.

[src/ui/package_table/package_table_status.cpp](../src/ui/package_table/package_table_status.cpp) keeps the
status text and CSS classes separate from table construction.

[src/ui/transaction/pending_transaction_context_menu.cpp](../src/ui/transaction/pending_transaction_context_menu.cpp)
builds right-click transaction actions for the selected row. The transaction controller owns the default action
when a row is activated.

### Transaction history

`Package -> Transaction History...` or Ctrl+Shift+H opens a read-only window backed by libdnf5 transaction
history. It lists recent package changes and lets the user filter them by package name, action, result, date range,
repository, architecture, or command text.
The Exact match checkbox limits package name searches to the complete name.

[transaction_history_view.cpp](../src/ui/history/transaction_history_view.cpp) loads history on a worker
thread and displays backend values instead of libdnf5 objects. It shows 100 package changes per page, with
Newer, Older, and direct page navigation. It does not show a total page count because that would require a
full scan before the window can be used. The navigation row shows how long the last search or page load took.

The backend applies filters while scanning history, so results are not limited to the visible page. It keeps
one query and retains matching rows already found. Older continues where the previous scan stopped, and
revisiting a page does not rescan newer transactions. Search starts a new query. Starting a package transaction
invalidates the current query before the history controls are restored.

Filters apply when the user presses Search or Enter in a filter entry, rather than on every keystroke.
The action checkboxes allow one, several, or all actions.
[transaction_history_filters.cpp](../src/ui/history/transaction_history_filters.cpp) trims search text and
validates local dates in YYYY-MM-DD format. The end date includes the whole day. Invalid or reversed ranges
are rejected before searching.

Ctrl+F focuses the main package search field and Ctrl+W closes the window. The window remains usable while a transaction
summary is open. While a package transaction is being applied, the window stays open but its controls are
disabled until Apply finishes. The window can still be closed. History is read-only. It cannot roll back,
replay, or undo transactions.

### Pending transaction controller

[src/ui/transaction/pending_transaction_controller.cpp](../src/ui/transaction/pending_transaction_controller.cpp)
handles the package action buttons.

It is responsible for:

- marking packages for install, upgrade, downgrade, remove, or reinstall
- marking all listed upgrade candidates as pending upgrade actions
- validating self-protected package rules
- clearing pending actions

After a change to the pending actions, the controller invalidates the prepared preview, refreshes the Pending tab,
and updates the table status and selected package actions without rebuilding the table.

[src/ui/transaction/pending_transaction_view.cpp](../src/ui/transaction/pending_transaction_view.cpp) builds
the Pending Actions tab and updates package action button labels.

It is responsible for:

- rebuilding the Pending Actions tab
- jumping from a pending action back to its package row
- updating the Apply button label and pending count
- keeping package action button labels aligned with pending actions

[src/ui/transaction/pending_transaction_apply.cpp](../src/ui/transaction/pending_transaction_apply.cpp)
handles preview and apply work.

It is responsible for:

- asking the transaction client for a preview
- showing the review dialog
- starting apply after confirmation
- clearing pending actions after success or after RPM work started
- refreshing package state after apply

Ctrl+Enter starts the same pending-transaction preview as the Apply button.

The `PendingAction` type is defined in [src/transaction/pending_action.hpp](../src/transaction/pending_action.hpp).
The UI stores the marked actions in
[src/ui/transaction/pending_transaction_state.hpp](../src/ui/transaction/pending_transaction_state.hpp).
Conversion from pending actions to a shared `TransactionRequest` lives in
[src/ui/transaction/pending_transaction_request.cpp](../src/ui/transaction/pending_transaction_request.cpp).

Upgradable rows are visible as repository candidates, but they represent an installed package with a newer
version available. The UI treats the main action as `Upgrade`. The pending row keeps the visible update NEVRA
so the user can jump back to the selected package, but the transaction request uses a package name and
architecture spec for dnf5daemon. The table keeps the installed version in the Version column and shows the
candidate version in the Update column. The Repo column shows the repository that provides the update.

In compact Search, List Packages, and List Upgradable views, Remove and Reinstall act on the currently
installed NEVRA represented by the compact upgrade row. When Latest only is disabled, available rows represent
exact repository versions, so Remove and Reinstall are available only on exact installed rows. Reinstall is
offered only when that exact installed NEVRA is still available from an enabled repository.

Downgradeable rows are older repository versions of an installed package. The main action becomes `Downgrade`,
and the transaction request uses the selected exact NEVRA. Install, upgrade, and downgrade actions are unique
by package name and architecture, so marking another install-side target for the same package replaces the
previous one. Exact install actions for install-only packages can coexist because DNF supports installing
several such versions side by side. Remove and reinstall actions remain tied to exact installed NEVRAs, so
parallel installed versions can be handled independently. Opening a pending exact installonly action from the
Pending Actions tab preserves that exact install meaning instead of reclassifying the row as an upgrade or downgrade.

Mark Listed Upgrades marks only valid upgrade candidates from the current table. It does not mark
downgradeable rows or intermediate newer rows.

[src/ui/transaction/pending_transaction_action_rows.cpp](../src/ui/transaction/pending_transaction_action_rows.cpp)
keeps those row-selection rules in one place. It also resolves which package actions are available for the
selected row, so details buttons, context menus, and row activation use the same answer. This is needed
because an update can be shown from either the installed package list or the upgradable package list.
The helper must not run libdnf queries because it is called while updating GTK controls.

### Transaction progress

[src/ui/transaction/transaction_progress.cpp](../src/ui/transaction/transaction_progress.cpp) manages the live
progress window shown while apply is running.

[src/ui/transaction/transaction_dialogs.cpp](../src/ui/transaction/transaction_dialogs.cpp) builds the
confirmation dialog shown before apply and the error dialog shown when preview fails. The repository signing
key prompt and its cancellation handling live in
[transaction_key_dialog.cpp](../src/ui/transaction/transaction_key_dialog.cpp). Apply failures remain in the
transaction progress window.

The progress window can receive progress messages after the apply request has started. The code keeps the
progress state alive while queued GTK callbacks are still pending.

The window also shows daemon-provided progress for the current apply phase. Downloads use activity mode
because the daemon reports individual downloads, not one reliable total for the full download phase.
Verification, transaction preparation, and RPM processing use the daemon's processed and total values. The bar
is not an overall transaction percentage.

The main window stays open while apply is running so the completion callback can finish the progress window cleanly.

## Background work pattern

UI code follows this pattern for slow work:

1. Read the current UI state.
2. Create a cancellable task.
3. Run backend work on a worker thread.
4. Return results through `GTask`.
5. On the GTK thread, check whether the result still applies.
6. Update widgets.

This keeps the window responsive and prevents old results from replacing newer state.

Stop is cooperative. A Stop button cancels the task state immediately, but the worker still has to reach a
safe cancellation point before it can return. Search and package list workers can now stop while waiting for
the shared Base. Repository refresh cancels both the dnf5daemon refresh call and the later libdnf5 Base reload.
Not every D-Bus or libdnf5 step can stop immediately.

## Refresh rules

Refreshing repositories or applying a transaction can change package metadata.

When that happens, the UI should:

- clear cached package search results
- refresh or republish the installed-package snapshot
- reload the current package view, or clear List Upgradable so stale upgrade rows are not left visible
- keep pending action state consistent with the visible rows

The shared task and spinner helpers live in [src/ui/common/widgets.cpp](../src/ui/common/widgets.cpp).
