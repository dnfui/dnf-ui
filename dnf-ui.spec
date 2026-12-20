# SPDX-License-Identifier: MIT
Name:           dnf-ui
Version:        0.12.1
Release:        1%{?dist}
Summary:        GTK interface for DNF5

License:        MIT
URL:            https://github.com/dnfui/dnf-ui
Source0:        %{url}/archive/refs/tags/%{version}.tar.gz#/%{name}-%{version}.tar.gz

BuildRequires:  appstream
BuildRequires:  dbus-daemon
BuildRequires:  desktop-file-utils
BuildRequires:  gcc-c++
BuildRequires:  gettext
BuildRequires:  meson
BuildRequires:  ninja-build
BuildRequires:  pkgconfig(catch2-with-main)
BuildRequires:  pkgconfig(gio-2.0)
BuildRequires:  pkgconfig(gtk4)
BuildRequires:  pkgconfig(libdnf5)

Requires:       dnf5daemon-server

%description
DNF UI is a graphical interface for DNF5 package management built with GTK 4
and libdnf5. It supports browsing available and installed packages, reviewing
transaction changes, and applying package transactions through dnf5daemon.

%prep
%autosetup -p1

%build
%meson -Dbuild_tests=true -Dwarning_level=3 -Dfinal_build=true
%meson_build

%install
%meson_install
%find_lang %{name}

%check
desktop-file-validate %{buildroot}%{_datadir}/applications/io.github.dnfui.dnfui.desktop
appstreamcli validate --no-net %{buildroot}%{_datadir}/metainfo/io.github.dnfui.dnfui.metainfo.xml
%meson_test --verbose

%files -f %{name}.lang
%license LICENSE
%doc README.md
%{_bindir}/dnfui
%{_datadir}/applications/io.github.dnfui.dnfui.desktop
%{_datadir}/icons/hicolor/48x48/apps/io.github.dnfui.dnfui.png
%{_datadir}/icons/hicolor/64x64/apps/io.github.dnfui.dnfui.png
%{_datadir}/icons/hicolor/128x128/apps/io.github.dnfui.dnfui.png
%{_datadir}/icons/hicolor/256x256/apps/io.github.dnfui.dnfui.png
%{_datadir}/icons/hicolor/512x512/apps/io.github.dnfui.dnfui.png
%{_datadir}/icons/hicolor/1024x1024/apps/io.github.dnfui.dnfui.png
%{_datadir}/metainfo/io.github.dnfui.dnfui.metainfo.xml

%changelog
* Sun Dec 20 2026 ErikMN <dnfui@proton.me> - 0.12.1-1
- Fix a transparent window when opening DNF UI in light mode with Yaru Blue

* Sat Dec 19 2026 ErikMN <dnfui@proton.me> - 0.12.0-2
- Fix a changelog test that blocked COPR builds on Fedora 44 and newer

* Sat Dec 19 2026 ErikMN <dnfui@proton.me> - 0.12.0-1
- Reduce peak memory use when browsing packages and loading package details
- Find missing changelogs in other enabled repositories and in the offline cache
- Keep the previous repository metadata when a refresh is stopped
- Make the package table easier to scan and show clearer messages when searches find no matches
- Mark or unmark the selected package from the toolbar, including marking installed packages for removal
- Clear package marks with Ctrl+Shift+L without clearing the results, and find shortcuts in the Help menu
- Tint the title bar while the app is busy and make download and install progress easier to see
- Show explicitly marked installs separately in the transaction preview and let Escape cancel it
- Make exact package searches easier in History, reset filters in one step, and keep results on invalid input
- Separate reloading the repository list from reviewing changes, show repository names and IDs in the
  confirmation, and warn before discarding unapplied edits
- Show memory and CPU readings before system information in Resource Monitor

* Sun Dec 13 2026 ErikMN <dnfui@proton.me> - 0.11.2-1
- Improve visual consistency of the package Details tab
- Fix incorrect error messages when cancelling package list exports
- Improve thread safety when checking protected packages
- Reduce unnecessary memory allocations and package metadata copying
- Simplify package action handling and transaction request validation
- Improve internal code readability and long-term maintainability
- Simplify development and build tooling
- Improve source code documentation and clarify important safety requirements
- Extend automated test coverage

* Fri Dec 11 2026 ErikMN <dnfui@proton.me> - 0.11.1-1
- Improve package details with aligned field names and values
- Improve readability of dependency information with formatted section headings
- Simplify search mode selection and fix the search options menu getting stuck
- Display the search term alongside the package result count
- Add Filter Results to the View menu with the Ctrl+Shift+F shortcut
- Clarify the transaction review button and empty upgrade list messages
- Improve search result handling after failed transactions
- Refresh the application icon
- Reduce unnecessary metadata copying when loading and sorting package lists
- Simplify internal code and improve maintainability
- Extend automated test coverage

* Thu Dec 10 2026 ErikMN <dnfui@proton.me> - 0.11.0-1
- Refresh the main window with a cleaner and less cluttered layout
- Group package actions and search options into dedicated menus
- Display pending packages directly in the main package list
- Show the number of pending changes on the Pending button
- Remove packages from the Pending view immediately when unmarked
- Move Clear and Apply to a dedicated transaction footer
- Improve status messages with color-coded backgrounds and icons
- Add convenient access to package table column settings
- Hide the search history panel by default to provide more space
- Simplify internal code and remove redundant implementation logic
- Improve maintainability, reliability and automated test coverage

* Sun Dec 06 2026 ErikMN <dnfui@proton.me> - 0.10.0-1
- Add convenient buttons to open and close the search history and package info panels
- Show project websites, licenses, installation dates and source RPMs in package details
- Open package project websites directly in the default web browser
- Improve download size accuracy for available package updates
- Improve window resizing and maximizing on small displays
- Allow toolbar controls to scroll when they cannot fit within the window
- Improve reliability when searches, repository operations and transactions overlap
- Rework the internal UI architecture for improved maintainability
- Simplify developer documentation and improve automated test coverage

* Thu Dec 03 2026 ErikMN <dnfui@proton.me> - 0.9.0-1
- Refresh the main window with cleaner buttons, more compact package rows and improved detail tabs
- Improve support for small screens with an adaptive search layout
- Automatically hide the search history panel on narrow windows to give the package list more space
- Improve visibility of the selected detail tab in High Contrast themes
- Fix selected package upgrades when a package changes architecture between releases
- Keep pending package actions consistent when upgrading packages that change architecture

* Tue Dec 01 2026 ErikMN <dnfui@proton.me> - 0.8.9-1
- Fix window resizing and maximizing on small displays
- Wrap action buttons and let package details tabs scroll on narrow windows
- Keep keyboard focus in the results area after clearing the package list
- Open the DNF5 Command Reference without highlighting the first command
- Reduce package list memory use by loading installation repository information only in package details

* Thu Nov 26 2026 ErikMN <dnfui@proton.me> - 0.8.8-1
- Use less memory when loading and displaying large package lists
- Release cached repository data after using Clear List
- Use less memory when exporting package lists to CSV

* Tue Nov 24 2026 ErikMN <dnfui@proton.me> - 0.8.7-1
- Add a read-only DNF5 command reference to the Help menu
- Improve UI responsiveness during repository refresh and transaction recovery
- Reduce memory overhead when loading installed packages
- Allow repeated searches directly from search history
- Report failures when saving package table column settings
- Use an upward arrow to distinguish available upgrades from pending upgrades
- Improve internal code quality, reliability, and test coverage

* Sat Nov 21 2026 ErikMN <dnfui@proton.me> - 0.8.6-1
- Add a Resource Monitor to inspect DNF UI memory and CPU usage
- Show package status with icons and colored badges in the Description tab
- Improve the keyboard shortcut legend with clearer styling
- Highlight additional package removals in the transaction preview
- Clear pending actions and reload package information after failed transactions

* Thu Nov 19 2026 ErikMN <dnfui@proton.me> - 0.8.5-1
- Make transaction history package searches much faster
- Add Exact match to transaction history to find changes for one package name
- Use Ctrl+A in List Unneeded to mark visible packages for removal
- Add Brazilian Portuguese, German, Spanish, and French translations
- Translate package counts in transaction summaries

* Wed Nov 18 2026 ErikMN <dnfui@proton.me> - 0.8.4-1
- Add separate Provides and Files modes to search by capability or owned file
- Open file requirements from Dependencies in Files search
- Warn when results use cached repository data or installed packages only
- Retry repository loading after an installed-only search

* Tue Nov 17 2026 ErikMN <dnfui@proton.me> - 0.8.3-1
- Make requirements in the Dependencies tab clickable to find packages that provide them
- Add a Package menu option to clear search history
- Add a clear button to the main search field

* Sun Nov 15 2026 ErikMN <dnfui@proton.me> - 0.8.2-1
- Enable Reinstall for upgradable packages when the installed version is still available
- Add Ctrl+A to mark listed upgrades when the package table has focus
- Keep installed packages correctly identified when repository metadata is unavailable
- Use the configured metadata cache when live and system cache loads fail
- Make repository refresh stoppable while it waits and allow more time for authorization
- Keep transaction history order consistent across pages

* Mon Nov 09 2026 ErikMN <dnfui@proton.me> - 0.8.1-1
- Filter package lists by name or summary while browsing
- Show expected installed size in a sortable Size column
- Restore smooth package list scrolling by removing hover tooltips
- Show action icons in the Pending list and improve icon fallbacks in transaction previews
- Rename the Common package tab to Details

* Sun Nov 08 2026 ErikMN <dnfui@proton.me> - 0.8.0-1
- Separate package descriptions and common details into tabs, with a button to copy the description
- Make package states and actions easier to read with clearer styling and tooltips
- Show package changes and warnings in a scrollable transaction preview, with totals and disk space below
- Explain previews with warnings but no changes, and show an upgrade icon when the desktop theme lacks one
- Speed up List Upgradable by using package summaries returned by DNF

* Mon Nov 02 2026 ErikMN <dnfui@proton.me> - 0.7.5-1
- Speed up transaction history page navigation by reusing the current history search
- Reject malformed transaction history dates before searching
- Preserve repository errors reported before changes are written

* Mon Oct 26 2026 ErikMN <dnfui@proton.me> - 0.7.4-1
- List unneeded installed dependencies from the Package menu without automatically removing them
- Keep the app responsive while saving exported package lists
- Make Discard Prepared Updates work with both supported dnf5daemon offline cleanup methods

* Thu Oct 22 2026 ErikMN <dnfui@proton.me> - 0.7.3-1
- Show complete installed package file lists with a filter for finding paths
- Allow selecting and copying individual file paths from large lists
- Show matching and total file counts while filtering
- Keep file list status messages visible when no file paths are available

* Sun Oct 18 2026 ErikMN <dnfui@proton.me> - 0.7.2-1
- Add Provides search to find installed and available packages by file ownership or RPM capability
- Support full file paths, filenames, and wildcard patterns in Provides searches
- Use cached file lists for offline Provides searches and report when required metadata is unavailable
- Move Search in description and Exact match into an Options menu while keeping Latest only visible

* Fri Oct 16 2026 ErikMN <dnfui@proton.me> - 0.7.1-2
- Fix startup hang on Fedora 45 with GTK 4.24

* Thu Oct 15 2026 ErikMN <dnfui@proton.me> - 0.7.1-1
- Follow GNOME's light and dark appearance preference at startup and while running
- Prevent transparent window backgrounds when switching appearance on GNOME
- Allow user CSS to override application styling

* Tue Oct 06 2026 ErikMN <dnfui@proton.me> - 0.7.0-1
- Prepare transactions that update the package service for installation at the next reboot
- Clearly show all changes that will be prepared for reboot before confirmation
- Show a persistent reminder when updates are prepared, including after reopening DNF UI
- Add Discard Prepared Updates to remove prepared updates without clearing current package marks
- Explain when prepared updates must be installed or discarded before applying other package changes

* Tue Sep 22 2026 ErikMN <dnfui@proton.me> - 0.6.4-1
- Show skipped packages as warnings instead of failing transaction previews
- Allow valid package changes to proceed when other packages are skipped
- Avoid reporting skipped upgrades as already up to date
- Show Release and Update Release columns by default
- Keep package browsing working after libdnf5 is upgraded while DNF UI is running
- Keep the main window disabled while package transactions are being applied
- Improve shutdown responsiveness while startup package data is loading

* Mon Sep 07 2026 ErikMN <dnfui@proton.me> - 0.6.3-1
- Show phase progress while applying package transactions
- Keep the available upgrade count current after package, repository, and transaction changes
- Speed up transaction preview preparation for installs and upgrades
- Close transaction dialogs automatically when the main window is closed

* Tue Aug 25 2026 ErikMN <dnfui@proton.me> - 0.6.2-1
- Show the available package upgrade count after startup and repository refresh

* Sat Aug 22 2026 ErikMN <dnfui@proton.me> - 0.6.1-1
- Allow sorting repositories by enabled state, ID, or name
- Highlight staged repository enable and disable changes
- Keep package and pending-action state accurate when a transaction reports failure after RPM work has started

* Sat Aug 22 2026 ErikMN <dnfui@proton.me> - 0.6.0-1
- Add a repository manager for viewing, enabling, and disabling configured repositories
- Review staged repository changes before applying them through dnf5daemon
- Add a Clear Pending action for discarding staged repository changes
- Make repository manager columns resizable for long repository IDs and names
- Refresh package data after repository changes and report the reload result

* Tue Aug 18 2026 ErikMN <dnfui@proton.me> - 0.5.6-1
- Add keyboard shortcuts for refreshing repositories and applying pending changes
- Improve toolbar grouping and package action icons
- Improve icon compatibility across GTK icon themes

* Wed Aug 05 2026 ErikMN <dnfui@proton.me> - 0.5.5-1
- Allow remove-only transactions in cold offline mode
- Show clearer repository and package download errors
- Keep apply failures in the transaction progress window without opening a second popup
- Improve cancellation responsiveness during transaction preparation and repository operations

* Sun Aug 02 2026 ErikMN <dnfui@proton.me> - 0.5.4-1
- Restore reinstall actions for installed packages that still exist in enabled repositories

* Sun Aug 02 2026 ErikMN <dnfui@proton.me> - 0.5.3-1
- Fix package-state handling for parallel installed versions and installonly packages
- Keep self-protection active after failed rediscovery
- Validate protected replacements from the complete dnf5daemon preview
- Require exact repository availability before offering reinstall
- Harden CSV export status updates and spreadsheet formula handling

* Sat Aug 01 2026 ErikMN <dnfui@proton.me> - 0.5.2-1
- Fix installed-row update information and upgrade actions in all-version views
- Keep installed-state refresh synchronized with the shared package Base
- Translate remaining package detail and transaction validation messages
- Show upgrade-target changelogs consistently and sort changelog entries newest first
- Avoid repeated config writes while dragging the package details divider

* Fri Jul 31 2026 ErikMN <dnfui@proton.me> - 0.5.1-1
- Fix package details and table values in all-version views
- Keep remove and reinstall actions on exact installed package rows
- Keep upgrade actions and pending status on the correct row

* Thu Jul 30 2026 ErikMN <dnfui@proton.me> - 0.5.0-1
- Add optional all-version browsing for Search and List Packages
- Add downgrade support for selected older package versions
- Keep Latest only as the default compact package view
- Update package details, status text, documentation, translations, and tests for multi-version browsing

* Sun Jul 26 2026 ErikMN <dnfui@proton.me> - 0.4.3-1
- Align transaction documentation with prepared dnf5daemon sessions
- Make repository key trust prompts cancellable
- Stabilize package table display and sorting values across installed-state refreshes
- Resolve selected installed package state from one snapshot
- Sort package versions and releases with RPM version rules
- Keep Details Status live and show it only when the Status column is hidden

* Sat Jul 25 2026 ErikMN <dnfui@proton.me> - 0.4.2-1
- Clarify installed-package snapshot change reporting
- Use typed daemon upgrade publication results instead of status-message control flow
- Simplify List Upgradable refresh ownership
- Fix UTF-8 case-insensitive filtering in transaction history
- Use one pending-action resolver for package table Status text, rendering, and export
- Show a retry message when stale package query results are rejected

* Tue Jul 21 2026 ErikMN <dnfui@proton.me> - 0.4.1-1
- Improve package search and backend state handling
- Simplify asynchronous ownership and BaseManager locking
- Show installed package origin in package details
- Update backend documentation

* Sun Jul 19 2026 ErikMN <dnfui@proton.me> - 0.4.0-1
- Use dnf5daemon as the source for List Upgradable
- Keep daemon-reported upgrades visible when optional package metadata is unavailable
- Reject stale upgrade rows after package or repository state changes
- Keep selected upgrades tied to daemon preview and apply
- Reduce package-table memory use during repeated large-list rebuilds
- Remove the obsolete transaction item-count limit

* Thu Jul 16 2026 ErikMN <dnfui@proton.me> - 0.3.8-1
- Add bulk marking of listed upgrades for selective system updates
- Keep bulk and individual upgrade actions consistent after metadata changes
- Prevent marking outdated package rows while a query is running
- Make package double-click follow the normal pending action rules

* Wed Jul 15 2026 ErikMN <dnfui@proton.me> - 0.3.7-1
- Allow DNF UI to mark its own package for upgrade
- Show dnf5daemon warnings when a preview returns no package changes
- Improve Fedora package review helper and source RPM packaging checks
- Update documentation for current transaction, backend, and test behavior

* Sun Jul 12 2026 ErikMN <dnfui@proton.me> - 0.3.6-1
- Load package files and dependencies only when their tabs are opened
- Keep the transaction history browser usable around transaction previews
- Show dnf5daemon resolve warnings in transaction previews
- Add issue reporting link to the About dialog

* Thu Jul 09 2026 ErikMN <dnfui@proton.me> - 0.3.5-1
- Change the desktop application ID to io.github.dnfui.dnfui
- Update desktop, AppStream, icon, RPM, and CI packaging paths for the new ID
- Serialize temporary changelog Base lifetime through BaseManager

* Wed Jul 08 2026 ErikMN <dnfui@proton.me> - 0.3.4-1
- Keep transaction history scans from blocking normal package searches
- Fix closing the transaction history browser while history is still loading
- Keep the final transaction progress status visible after late progress updates

* Tue Jul 07 2026 ErikMN <dnfui@proton.me> - 0.3.3-1
- Add read-only transaction history browser
- Add transaction history filtering, paging, and keyboard shortcuts
- Improve responsiveness when jumping to pending package actions
- Improve translations for package details and status text
- Polish main window styling

* Thu Jul 02 2026 ErikMN <dnfui@proton.me> - 0.3.2-1
- Load package changelogs only when the Changelog tab is opened
- Add package table CSV export from the File menu and Ctrl+E
- Improve the empty package table message with useful shortcuts
- Translate package details labels

* Tue Jun 30 2026 ErikMN <dnfui@proton.me> - 0.3.1-1
- Show package status in the Info tab
- Fix search casing so installed packages keep the same repository status
- Improve dnf5daemon apply cancellation during UI teardown
- Move backend BaseManager code into the backend source directory
- Clean up internal UI names and contributor documentation links

* Sat Jun 27 2026 ErikMN <dnfui@proton.me> - 0.3.0-1
- Add configurable package table columns with saved visibility settings
- Add reset action for package table columns
- Sync manual repository refresh with dnf5daemon and the UI package cache
- Align List Upgradable with the resolved dnf5daemon Upgrade All preview
- Avoid stale upgrade rows and details after repository refresh

* Sat Jun 20 2026 ErikMN <dnfui@proton.me> - 0.2.5-1
- Speed up List Upgradable and Upgrade All preview preparation
- Add repository signing key approval prompts for dnf5daemon transactions
- Improve preview cancellation and selected package reload responsiveness
- Keep transaction summary dialog callbacks safe during window shutdown
- Add Ctrl+L shortcut for clearing the package list

* Fri Jun 19 2026 ErikMN <dnfui@proton.me> - 0.2.4-1
- Align List Upgradable with dnf5daemon transaction previews
- Add wildcard package search using * and ?
- Improve repository refresh and transaction apply coordination
- Make List Upgradable Stop cancel daemon preview work
- Clarify local repository-candidate status wording

* Fri Jun 19 2026 ErikMN <dnfui@proton.me> - 0.2.3-1
- Show installed and update versions separately for upgradable packages
- Show the repository that provides each upgradable package
- Allow DNF UI and dnf5daemon upgrades while still blocking unsafe removal
- Keep package query Stop feedback visible until backend work finishes
- Improve transaction preview safety and replaced-package reporting

* Tue Jun 16 2026 ErikMN <dnfui@proton.me> - 0.2.2-1
- Add repository signing key approval during transactions
- Show live repository refresh progress
- Improve cancellation handling for search and selected-package reloads
- Harden dnf5daemon preview parsing and resolve result handling
- Keep exact package reloads off the GTK thread

* Sat Jun 13 2026 ErikMN <dnfui@proton.me> - 0.2.1-1
- Force repository metadata refresh when using the Refresh repositories button
- Allow repository refresh to be stopped from the UI while the current repo check finishes
- Improve transaction safety around dnf5daemon session handling
- Use dnf5daemon's native Upgrade All handling
- Block transactions that would remove dnf5daemon-server
- Prevent Upgrade All from upgrading DNF UI itself
- Avoid periodic installed-package refresh while a transaction is applying
- Fix failed preview session cleanup

* Mon Jun 08 2026 ErikMN <dnfui@proton.me> - 0.2.0-1
- Use DNF5 dnf5daemon for transaction preview and apply
- Remove the custom privileged transaction service
- Add dnf5daemon transaction tests and native apply test target
- Improve stale-preview apply failures
- Block removal of dnf5daemon-server from DNF UI

* Tue Jun 02 2026 ErikMN <dnfui@proton.me> - 0.1.7-1
- Cache improvements
- Search improvements
- Search timer
- UI polish

* Wed May 27 2026 ErikMN <dnfui@proton.me> - 0.1.6-1
- Make transaction preview fail closed for unsupported resolved actions
- Split test-only transaction service hooks out of the installed service
- Authorize system-bus preview requests before privileged preview work starts
- Fix search cache reuse after the shared backend Base is dropped and recreated
- Improve transaction service test coverage and supporting documentation

* Fri May 15 2026 ErikMN <dnfui@proton.me> - 0.1.5-1
- Polish the package list, history panel, details tabs, and status markers
- Keep long transaction messages from widening the progress window
- Show plain package versions in the package table
- Reduce memory kept after installed package listing
- Improve Stop feedback while package queries are shutting down

* Sun May 10 2026 ErikMN <dnfui@proton.me> - 0.1.4-1
- Harden transaction service request ownership checks
- Improve transaction progress reporting during apply
- Split transaction and package table code by responsibility
- Add Fedora review and native dependency documentation

* Fri May 08 2026 ErikMN <dnfui@proton.me> - 0.1.3-1
- Fix upgradeable package actions and labels
- Show installed package details for upgradeable package rows
- Add regression tests for upgradeable package handling

* Wed May 06 2026 ErikMN <dnfui@proton.me> - 0.1.2-1
- Reduce memory retention after package queries and transactions
- Serialize libdnf Base access and teardown
- Improve changelog metadata loading for package details

* Fri May 01 2026 ErikMN <dnfui@proton.me> - 0.1.1-1
- Add upgrade-all support
- Add upgradable package listing
- Improve documentation and tests

* Thu Apr 30 2026 ErikMN <dnfui@proton.me> - 0.1.0-1
- First public test release
