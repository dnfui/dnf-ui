# Backend internals

This document explains how **DNF UI** talks to libdnf5.

For source-backed libdnf5 assumptions, see [External API assumptions](api-assumptions.md).

## Public backend contract

The UI uses [src/dnf_backend/dnf_backend.hpp](../src/dnf_backend/dnf_backend.hpp).

The header exposes plain values such as `PackageRow`, search options, installed package state and history records.
GTK code uses this API for queries, details, installed-state checks, RPM version comparisons and table sorting.
It must not depend on libdnf5 types.

The same API provides lifecycle operations for loading metadata, checking the generation, rebuilding or freeing the Base.
`BaseManager` and its read guards are internal to the backend.

## BaseManager

[src/dnf_backend/base_manager.cpp](../src/dnf_backend/base_manager.cpp) manages the shared libdnf5 `Base`.

The Base can be in one of three repository states:

- `LIVE_METADATA`: normal repository metadata loaded
- `CACHED_METADATA`: live repository refresh failed, cached metadata loaded
- `INSTALLED_ONLY`: only the local installed package database is available

Most UI queries use serialized read access through `BaseManager::acquire_read`.
The access is serialized because read-only `PackageQuery` work can still touch shared libdnf5 `Base` internals.
Installed-package snapshot refresh uses `BaseManager::acquire_system_only_read_after_dropping_cached_base`.
While holding the BaseManager lock, it drops the shared cached Base and constructs a short-lived system-only Base for
the local rpm database scan.
This prevents another worker from recreating the shared Base between cache invalidation and the installed-package scan.

The temporary system-only Base is destroyed before the manager lock is released.
The shared Base remains empty after the scan and is rebuilt on demand by the next normal package query.
This cache invalidation does not increment the Base generation because repository metadata was not refreshed.
The separate `acquire_system_only_read` path remains for temporary local rpm database reads that must
not invalidate the shared Base.

The Base has a generation counter.
When the Base is rebuilt, the generation is incremented.
UI tasks use that value to reject outdated results after refreshes and transactions.

Provides searches match RPM capabilities using the normal Base without requesting optional file lists.
Files searches use a temporary Base that requests DNF5's optional `filelists` metadata.
This finds files belonging to uninstalled packages, including paths not listed in primary metadata.
The temporary Base uses the same serialization lock and is released when the search finishes.
It does not replace or discard the normal cached Base.
Ordinary package queries, startup, and repository refresh keep their existing metadata requirements
and offline fallback behavior.
Files searches retry the configured cache, then the system cache if live loading fails, and report an error when file
lists are unavailable rather than silently returning incomplete results.
Repositories containing queryable packages must actually supply file-list metadata.
Requesting the optional metadata alone is not sufficient.

## Base lifetime and search cache

The shared Base is heavyweight libdnf5 state.
Normal package-query workers drop it when they finish so repository metadata does not stay resident just
because the user ran one query.
Search, List Installed, List Unneeded, List Packages, List Upgradable, and exact selected-package
reload workers use this policy.
If a worker was cancelled, it skips the drop so Stop does not block again while trying to release cached metadata.

Dropping the shared Base is a memory policy.
It does not mean that repository metadata was refreshed, and it does not increment the Base generation.
The next normal query rebuilds the Base on demand and continues using the current generation unless a real rebuild
publishes a replacement Base.

The search cache stores completed Search results as copied `PackageRow` values, not libdnf5 objects.
These results can survive the release of the shared Base.

Packages, Provides, and Files searches each retain up to three entries with independent eviction.
They share the same generation and invalidation epoch, so refresh and Clear Cache invalidate all search modes.

A search result stores two counters: the Base generation and the search cache epoch.
The generation changes when a repository refresh or transaction rebuild replaces the Base.
The epoch changes whenever the UI clears the search cache, even if the Base generation stays the same.
Repository refresh, transaction completion, periodic installed-state refresh and Clear Cache advance the epoch.
A worker must not store results from an old generation or epoch in the cache.

All-version searches bypass the search cache because they can contain many more rows than the compact Latest only view.

## Repository refresh

Refresh Repositories updates both the daemon and the local Base.
The daemon first expires its metadata cache, resets its session and reads the repositories.
**DNF UI** then forces a refresh of its local Base, which supplies the table and details.

The refresh session is opened without preloading installed packages or available repositories.
The refresh code must expire metadata before asking dnf5daemon to load repositories again.

After refresh, normal package views are reloaded from the new Base.
If List Upgradable is visible, the table is cleared instead of left on screen, because those rows came from the previous
daemon upgrade snapshot.
The app asks the user to press List Upgradable again so a fresh dnf5daemon upgrade list is loaded explicitly.

If the daemon cache directory does not exist yet, the clean step is treated as already clean.
The refresh still resets the daemon session and loads repositories.

Refreshing only one side could leave the table and the daemon using different repository information.

## Base cancellation

**DNF UI** has two places where Stop needs help from the backend:

- repository refresh
- package query workers waiting for the shared Base

Repository refresh passes the same `GCancellable` to the dnf5daemon D-Bus calls and `BaseManager::rebuild`.
When the user presses Stop, the UI asks both the daemon call and the later UI Base rebuild to stop.
The same cancellation path is used when the main window is closed during repository refresh.

This is cooperative cancellation.
It cannot kill arbitrary libdnf or D-Bus work immediately, but stopped refresh work must not
publish a partial replacement Base.

Package query workers pass their `GCancellable` directly to BaseManager.
This lets a stopped search or package list task give up while it is waiting for the shared Base lock or while Base
initialization is starting.

## Query flow

[src/dnf_backend/dnf_query.cpp](../src/dnf_backend/dnf_query.cpp) builds the package rows used by search,
browse, and installed-list views.

The backend provides separate queries for installed packages, browsing, searching and exact-NEVRA lookups.
The available metadata lookup also supplies details for daemon upgrade rows.

The browse and search views merge repository candidates with installed-only packages.
The visible result keeps one row for each package name and architecture pair when Latest only is enabled.
When Latest only is disabled, the visible result keeps one row per exact available NEVRA and adds
missing exact installed NEVRAs.
Duplicate repository copies of the same exact NEVRA are hidden.

When an exact installed NEVRA is also present in an enabled repository, the all-version view keeps one row for that
NEVRA and annotates it with installed state and its newest visible repository candidate.

Normal search is substring based.
If the search term contains `*` or `?`, normal search treats it as a wildcard pattern.
Exact search remains literal.

The GTK controller captures the description, exact-match, and Latest only checkboxes once for each search request.
That same option snapshot is used for the search cache key and passed to the backend worker, so a queued search does not
depend on later checkbox changes.
Changing Latest only does not reload the table by itself.
It affects the next Search or List Packages request.

List Unneeded uses libdnf5's `PackageQuery::filter_unneeded()` to list installed dependencies no longer required by
user-installed packages.
It shares the installed-list worker, retains the complete installed snapshot for status and pending actions, and does
not create an autoremove transaction.
An unneeded package is not necessarily removable.
dnf5daemon still resolves and validates any manually marked removal.

The List Upgradable view uses dnf5daemon to decide which upgrades exist.
The worker refreshes installed-package state, loads the daemon upgrade targets, asks libdnf5 for matching package
metadata and exact installed-version availability for Reinstall, and then refreshes installed-package state again.

If installed state changed while the daemon result was being loaded, the result is rejected and the user
must reload List Upgradable.
The GTK completion stores the daemon targets in the shared daemon upgrade snapshot only when it
accepts the matching table rows.
Missing metadata does not hide a daemon-reported upgrade.
In that case the table keeps a basic row built from the daemon target.

This keeps the list honest: libdnf5 can add metadata to daemon-reported upgrade rows.
It no longer decides which rows appear in List Upgradable.

## Installed snapshot

[src/dnf_backend/dnf_state.cpp](../src/dnf_backend/dnf_state.cpp) keeps cached state about installed packages.

It stores:

- exact installed NEVRAs
- installed rows keyed by package name and architecture
- package names that own the running GUI executable

The installed snapshot lets the UI classify package rows without doing a fresh libdnf5 query for every table update.

When one UI decision needs several installed-state answers for the same row, the backend resolves
them together from one snapshot.

The snapshot also helps the UI find the installed package behind an available update row.
Installed rows with an update carry the candidate NEVRA, so the GTK thread does not need another package query.
See [Request model](transactions.md#request-model) for choosing the correct package ID and transaction spec.

The snapshot is updated only after a complete installed-package scan.
Cancelled queries do not publish partial installed state.

## Package status

`dnf_backend_resolve_installed_package` classifies one visible row as:

- available
- upgradeable
- older in repository
- installed
- local only
- installed newer than repository

Exact installed rows use the repository-candidate relation stored on the row when available.
Available rows fall back to the installed snapshot so the table can show when repository metadata contains a newer or
older candidate without duplicating rows.
The same resolved value also carries exact-installed state and the installed row for the same
package name and architecture.

When several EVRs of the same package name and architecture are installed, upgrade availability is based
on the newest installed EVR.
Older installed rows remain installed rows even when a newer repository candidate exists, because install-only packages
such as kernels can be installed side by side.
Package rows also carry DNF's install-only classification so the pending transaction model can allow several exact
install actions for install-only packages without hardcoding kernel package names.
Installed rows carry whether their exact NEVRA is still present in enabled repository metadata.
The UI uses that value to decide whether Reinstall can be offered without running a repository query from GTK code.

The Status column describes local package metadata, not a resolved transaction.
List Upgradable keeps the daemon target on each row so the update columns and Mark for Upgrade use the same snapshot.

## Self protection

The backend finds the current executable path and asks libdnf5 which installed package owns it.
Transaction safety policy is documented in [transactions.md](transactions.md).

The discovered package owner is treated as a process-lifetime safety boundary.
If a later lookup cannot rediscover the package, for example after the running executable has been replaced by an
upgrade, the established protected package name is kept instead of being cleared.

The relevant functions are:

- `dnf_backend_is_self_protected_package_name`
- `dnf_backend_is_self_protected_transaction_spec`
- `pending_transaction_validate_request`

## Package details

[src/dnf_backend/dnf_details.cpp](../src/dnf_backend/dnf_details.cpp) formats text for the package details panel.

It provides:

- package summary and metadata
- installed file list
- dependencies
- changelog

These helpers perform read-only libdnf5 queries and do not mutate the installed snapshot.
Package information contains the description and labeled metadata fields rather than a complete text report.
The backend CLI formats its own text output from those fields.
The file list query returns individual paths without formatting them as text.
The UI distinguishes an unavailable file list from an installed package with no recorded files.
The shared Base does not request optional changelog metadata.
Installed changelogs come from local rpmdb metadata.
Available changelogs use a temporary Base with repository `other` metadata, after releasing the shared Base read lock.
Live and cached repository changelog loads omit the installed repository because the normal Base has already checked it.
When complete normal metadata identifies a single matching package, the temporary Base first loads only its enabled
repository.
Ambiguous matches, incomplete or cached normal metadata, and a removed repository use unrestricted loading.
The completeness check is performed once per cached normal Base, only when needed.
A live load error proceeds directly to the ordinary cache fallback.
If the restricted load supplies no changelog, retry with the other enabled repositories.
Omit the original repository from that live retry only when it supplied no packages.
The temporary read holds the manager lock until its Base is destroyed.
All package details queries pass cancellation through to Base acquisition and metadata loading.

A compact update row represents an installed package and the version that could replace it.
Description, Details, Files and Dependencies describe the installed version when it is known.
The Changelog describes the available update.
For List Upgradable, the update version and changelog use the attached daemon target instead of
a separate libdnf5 candidate.

When Latest only is disabled, each available row uses selected-version context, including the
globally newest available version.
This makes Description, Details, Dependencies, and Changelog describe the exact selected NEVRA.
Files remains available only when that exact NEVRA is installed.

## Transaction history

[dnf_history.cpp](../src/dnf_backend/dnf_history.cpp) reads history using a reusable query backed
by a private system-only Base.
Long history scans do not hold the shared BaseManager lock.
The query keeps the current filter, scan position, and matching rows so page navigation can continue without rebuilding
the Base or rescanning newer transactions.

## Transactions

Transactions use the daemon client, not the read-only backend.
See [Transaction flow](transactions.md) for request construction, preview parsing, Apply and recovery.

## Internal helpers

[src/dnf_backend/dnf_internal.hpp](../src/dnf_backend/dnf_internal.hpp) is shared by backend
implementation files and backend tests.

It is not a public UI contract.
New UI code should include `dnf_backend.hpp` instead.
