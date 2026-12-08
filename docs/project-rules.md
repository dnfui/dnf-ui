# Project rules

AI tools can help with the project, but humans must be able to understand, review, test and explain the code they merge.

## Human control

Every important behavior should be explainable without asking an AI tool.
Prefer small focused patches to large rewrites.
Add abstractions only when they make the code easier to understand.

Comments should explain intent, boundaries or non-obvious behavior.
Tests should protect important behavior rather than private implementation details.
If code cannot be explained, review it, document it, simplify it or remove it.

## Privilege boundary

The GTK application stays unprivileged.
Package changes must go through dnf5daemon, which handles Polkit authorization.
Validate requests before sending them to the daemon.
Keep preview and Apply separate so the user can review changes before they happen.

## Package state rules

Package rows are plain values that GTK can display without knowing libdnf5 internals.
libdnf5 supplies package rows, details and installed state.
dnf5daemon decides which packages appear in List Upgradable and resolves all transactions.
A newer repository candidate in the Status column does not guarantee that the daemon can upgrade it.

Keep all daemon-reported upgrades visible, even when matching libdnf5 metadata is missing.
Do not add upgrades that the daemon did not report.
Details for upgradable packages describe the installed version unless the text clearly identifies update information.
List Upgradable must use the attached daemon target for update information.

Installed package checks must not load repository metadata when local rpmdb state is enough.
Repository refresh can change available package information but must not pretend to install or remove packages.

## libdnf5 access

Keep libdnf5 behind the backend API and dnf5daemon behind its service clients.
GTK code must not use libdnf5 types directly.
Access to the shared Base must stay serialized.
Use a system-only Base for installed-only checks.

Dropping the cached Base is a memory choice.
Review that choice when query speed or memory use changes.
Search cache entries are bounded copies of package rows and may survive Base release.
A changed Base generation invalidates old results, and known package state changes must explicitly clear the cache.

## Transactions

Preview must show the package actions the user is about to approve.
Apply must use the same daemon session and transaction that the user approved.
If that session is no longer valid, require a new preview.

Progress should describe useful stages without becoming a debug log.
Refresh package state after a successful live Apply.
Failed or cancelled transactions must leave the user able to try again.

See [Transaction flow](transactions.md) for recovery and offline preparation rules.

## UI behavior

Slow package work must not run on the GTK thread.
Keep the UI responsive during queries, preview, Apply and repository refresh.
Stop and cancel wording must reflect what can actually be interrupted.

The table, details, context menu and pending actions must agree about the actions available for a selected package.
UI polish should improve clarity, click targets or readability.

## Review checklist

Before merging, make sure a maintainer can explain the change and why it is needed.
Check that the rules above still hold, and add focused tests for important behavior when needed.
The code should be easier for a human to follow.
