# Testing

This document explains the test layout and what each group protects.

For the external API behavior these tests help protect, see [External API assumptions](api-assumptions.md).

## Common commands

Run the native test suite from the repository root:

```sh
make test
```

Run all test groups under a virtual display, requiring GTK to open a display.
The `test` target enables the Meson test build, unlike plain `make`.
On Fedora, `xvfb-run` needs `xorg-x11-server-Xvfb` and `xorg-x11-xauth`.

```sh
DNFUI_TEST_REQUIRE_DISPLAY=1 xvfb-run -a dbus-run-session -- make test
```

After building the tests with `make dnfui-tests` or `make test`, run just the GTK cases:

```sh
DNFUI_TEST_REQUIRE_DISPLAY=1 xvfb-run -a dbus-run-session -- \
  build/debug/test/dnfui-tests "[gtk]"
```

These commands do not enable the opt-in tests that require real package or repository changes.

Build the application and backend CLI and run the test suite in Docker without a host display:

```sh
make dockersetup
make dockertest
```

The development image includes Xvfb. The test target requires a working display so GTK tests cannot silently skip.
The real daemon and offline cached metadata tests remain separate targets.

Run the offline cached metadata smoke tests separately:

```sh
make dockerofflinetest
```

Run the dnf5daemon transaction client tests in Docker:

```sh
make dockerdnf5daemontest
```

That Docker target also creates a disposable disabled repository and verifies that the repository client can enable it
and disable it again through fresh dnf5daemon sessions.
The test repository does not need package metadata because repository listing and enabled-state changes do not load
available package data.
It also builds two versions of a small local RPM.
With the older version installed, it checks a selected upgrade preview through dnf5daemon.
It then installs the newer version and checks an exact downgrade preview.
The test removes the package and repository before continuing.
The scheduled GitHub CI runs this Docker target daily against the current Fedora-packaged
dnf5daemon in `fedora:latest`.

**Use a disposable Fedora system for the next command.**
Even though this target skips daemon Apply tests, its setup uses `sudo dnf5` to remove `cowsay`
(or your configured test package):

```sh
make dnf5daemontest
```

Set `DNFUI_TEST_DNF5DAEMON_INSTALL_SPEC` to use another package.
On exit, the script tries to reinstall the package if it was installed before the test.
It does not record or restore the exact version.
The optional downgrade preview test runs when `DNFUI_TEST_DNF5DAEMON_DOWNGRADE_SPEC` names a safe installed package
version that can be downgraded in the test environment.
To also test real dnf5daemon apply calls, use a disposable Fedora VM or test machine.
This command performs package transactions in addition to the setup changes described above and
requires dnf5daemon authorization:

```sh
make dnf5daemonapplytest
```

On a native Fedora test machine, installing `dnf5daemon-server-polkit` lets the apply tests run without a
desktop authorization prompt.

Without that package, run `make dnf5daemonapplytest` from the desktop session where a Polkit authentication agent can
show the authorization dialog.
Running the apply target over SSH may fail with `Not authorized`.

## Test types

The project uses:

- Catch2 tests under [test/unit](../test/unit)
- Docker helpers under [docker](../docker)

The Catch2 tests are the fastest place to check backend and client behavior.

## Test dependencies

The test build needs:

- `pkgconfig(gio-2.0)`
- `pkgconfig(catch2-with-main)`

On Fedora, `catch-devel` provides `pkgconfig(catch2-with-main)`.

## Catch2 tests

Tests live in [test/unit](../test/unit) and are registered in [test/meson.build](../test/meson.build).
The `dnfui-tests` executable covers backend queries, daemon clients, UI components, and transaction rules.
Meson runs the BaseManager cases as a separate group using the same executable and private repository caches.
Opt-in tests that use the real daemon run separately, without overlapping the other groups.
The separate `dnfui-color-scheme-tests` executable checks theme behavior.
See the [Catch2 tutorial](https://github.com/catchorg/Catch2/blob/devel/docs/tutorial.md) for writing tests.

For UI work, start with these existing tests:

| Area                                            | Test file in `test/unit`                                       |
| ----------------------------------------------- | -------------------------------------------------------------- |
| Main window sizing and toolbar scrolling        | `test_main_window_layout.cpp`                                  |
| Search options and history                      | `test_package_query_view.cpp`                                  |
| Table interactions                              | `test_package_table_view.cpp`                                  |
| Table sorting and status                        | `test_package_table_sort.cpp`, `test_package_table_status.cpp` |
| Daemon upgrade rows                             | `test_package_table_upgrade_rows.cpp`                          |
| Details presentation, file filtering, and reset | `test_ui_helpers.cpp`                                          |
| Task lifetime, cancellation, and Base release   | `test_widget_tasks.cpp`                                        |
| Window availability, selected action labels     | `test_ui_helpers.cpp`                                          |
| Pending action identity                         | `test_pending_transaction_action_rows.cpp`                     |
| Transaction request validation                  | `test_pending_transaction_request.cpp`                         |
| Confirmation and window locking                 | `test_transaction_dialogs.cpp`, `test_ui_helpers.cpp`          |
| Failed Apply recovery                           | `test_failed_apply_refresh_state.cpp`                          |
| Repository Apply model                          | `test_repository_apply_model.cpp`                              |
| Repository Apply operation                      | `test_repository_apply_operation.cpp`                          |
| Transaction history                             | `test_transaction_history.cpp`                                 |

The repository Apply tests substitute operations to avoid modifying system repositories.
Offline and daemon client fixtures cover request and response behavior without applying system package changes.
Real daemon tests are separate opt-in workflows.

Use standalone views for local GTK behavior and plain state or model tests for package rules where possible.
GTK tests skip when a display is unavailable unless `DNFUI_TEST_REQUIRE_DISPLAY` is set.
Tests that open windows, including dialog and color scheme tests, need a display.

### Main window sizing on small displays

The top controls wrap at smaller widths.
Keep their minimum size inside the scrollable area so translated labels and extra rows cannot set the
minimum size of the whole window.
GTK sends that minimum to the compositor, which may leave the window oversized or unable to fill
the work area when maximized.
See [issue #30](https://github.com/dnfui/dnf-ui/issues/30).

The GTK layout test allocates the assembled window at compact and wide sizes and checks both scroll axes.
When changing the main window layout, also check window sizing under GNOME Wayland:

1. Use French and a short logical work area, such as 800 by 485 pixels.
   Restore the window, narrow it to about 640 logical pixels, then maximize it.
   Check that the window fills the available work area.
2. With the window short and narrow, tab through the controls and back again.
   Check that hidden controls scroll into view and that the package list remains independently scrollable.
3. Repeat with enlarged text.
   At a size that accommodates the full toolbar, check that the controls remain fully visible and neither
   toolbar scrollbar is needed.

## Daemon smoke tests

Use Docker and native Fedora testing to verify upgrade-target listing, preview, apply, cancel, failure, session cleanup,
and repository enable or disable behavior.

### Additional removal warning

In a disposable Fedora environment, preview a removal that also removes unmarked packages.
Verify that requested and additional removals are shown separately, with a warning icon on the
additional removals heading.
Upgrade replacements must stay under To be replaced.
Check that removing one exact installed version does not treat another version with the same name and
architecture as explicitly marked.

### Failed live Apply recovery

Use fault injection in a disposable VM or container to test:

- Failure before RPM starts.
- Failure after RPM has changed some packages.
- Lost D-Bus communication after Apply, including a missed transaction-start signal.

Check that the progress window warns about possible changes, pending marks clear, and package operations stay disabled
until recovery finishes.
The package list must reload or remain empty if rebuilding or reloading fails.
Verify that retrying requires new marks and a new preview, Upgrade All works after recovery, and failed offline
preparation preserves marks.

Document the fault, whether the start signal arrived, and installed package state before and after.
Unit tests cover only recovery state transitions.
See [Apply](transactions.md#apply) for the recovery behavior.

Do not interrupt an RPM transaction on a production system to test this behavior.

### Native repository key prompt test

Use a disposable Fedora VM or test machine.
Do not use your main system for this test.

Create the local signed test repo:

```sh
utils/setup_gpg_key_prompt_test_repo.sh setup
```

Run **DNF UI** from the branch:

```sh
make run
```

Search for:

```sh
dnfui-gpg-test-package
```

The key prompt can appear while preparing the preview or while applying the transaction.
Both paths must ask before trusting the key.

First, click `Reject` in the key prompt.
The transaction should fail without installing the package.
Run `utils/setup_gpg_key_prompt_test_repo.sh status` and check that no test key was imported.

Start the same transaction again, then close the prompt without trusting the key.
Check again that the package was not installed and that no test key was imported.

The Apply progress window is not user-cancellable.
Cancellation after UI approval but before daemon confirmation is covered by a unit test.

Run `utils/setup_gpg_key_prompt_test_repo.sh restore` before the accept test.

Run `utils/setup_gpg_key_prompt_test_repo.sh setup` again and repeat the transaction.
Click `Trust Key` and check that the transaction continues.
The status command should show the installed package and imported test key.

Restore the disposable test machine:

```sh
utils/setup_gpg_key_prompt_test_repo.sh restore
```

Run the Docker app target with networking disabled:

```sh
DOCKER_NETWORK_MODE=none make dockerrun
```

Run the Docker app target with the Swedish translation:

```sh
LANG=sv_SE.UTF-8 LANGUAGE=sv make dockerrun
CONTAINER_RUNTIME=podman LANG=sv_SE.UTF-8 LANGUAGE=sv make dockerrun
```

Run the Docker app target with the Brazilian Portuguese translation:

```sh
LANG=pt_BR.UTF-8 LANGUAGE=pt_BR make dockerrun
CONTAINER_RUNTIME=podman LANG=pt_BR.UTF-8 LANGUAGE=pt_BR make dockerrun
```

## Memory checks

Run a quick smoke test under Valgrind Memcheck:

```sh
make memcheck
```

Run the desktop app under Valgrind Memcheck:

```sh
make memcheck-app
```

Memcheck logs are written under `build/memcheck/`.

The default Memcheck setup fails on definite and indirect leaks from this project.
Reachable and possible leak noise from GLib, GTK, DNF, and related libraries is suppressed in
`utils/valgrind-dnfui.supp`.

Useful options:

```sh
MEMCHECK_SMOKE_FILTER="Transaction request validation rejects an empty request" make memcheck
MEMCHECK_SMOKE_TIMEOUT=5m make memcheck
MEMCHECK_SMOKE_TIMEOUT=10m make memcheck
```

### Package table memory regression check

Use this before releases that change package table storage, package query workers, all-version listing, or List
Upgradable row handling:

1. Start **DNF UI** and record process memory after the first window is idle:

   ```sh
   pid="$(pgrep -n dnfui)"
   grep -E 'Rss|Pss|Private' "/proc/$pid/smaps_rollup"
   ```

2. Run `List Packages` ten times, waiting for each run to finish before recording memory again.
3. Repeat with `List Installed`, a broad `Search`, and `List Upgradable`.
4. Repeat Search and List Packages with Latest only disabled.
5. Alternate Latest only and all-version searches to verify all-version rows do not
   accumulate outside the visible table.
6. Alternate `List Upgradable` and `List Packages` a few times to verify old daemon-backed rows are released.
7. A high but stable value is acceptable.
   Continued substantial growth after every completed run is a release blocker.
8. Run `make memcheck-app` once if memory keeps growing or if table row ownership changed.

## Docker notes

The container runs its own system bus and dnf5daemon.
One test previews the same removal in two sessions.
After the second session removes the package, the test checks that Apply fails in the first session
and that the client can close that session.
Use native Fedora to test desktop Polkit prompts.

## Fedora review checks

See [RPM packaging](development.md#rpm-packaging) for build, rpmlint and mock commands.
Keep the rpmlint output for the source RPM and all binary RPMs for the package review.
Use the Fedora release and architecture that match the review.
Running mock may require membership in the `mock` group.

Reference: <https://docs.fedoraproject.org/en-US/packaging-guidelines/ReviewGuidelines/>

## What to test after changes

For documentation-only changes, run `git diff --check`.

For comments inside C++ source files, also run a target that compiles the changed files.

For UI changes, run the affected tests with a display and exercise the changed workflow.
In particular, verify that stale task results cannot replace the current selection and that one operation finishing
cannot unlock controls still restricted by another.
For backend query changes, run the relevant Catch2 tests.

For transaction changes, test the dnf5daemon Docker path and then verify apply behavior on native Fedora with a real
desktop Polkit prompt.

For package apply behavior, use test packages that are safe to install and remove in the test environment.

## Quiet upgrade-count checks

After changes to `package_query_upgrade_indicator.cpp`, verify on a desktop that a successful startup check updates the
List Upgradable button count without loading the package table.
Run Refresh Repositories and check that the count updates again after the refresh completes.
Check that starting a package list or transaction preview does not let a quiet count refresh interrupt active work.
Pressing List Upgradable must still fetch and display the full daemon-reported upgrade list.

## Unneeded package listing checks

1. Choose Package > List Unneeded and compare the results with `dnf5 repoquery --unneeded`.
2. Verify the list is read-only and only changes packages after explicit removal marking, preview, and approval.
3. While listing, use the List Installed button in Stop mode.
   Check that cancelling leaves the previous displayed results unchanged and the controls usable.
4. Change the installed package set, then reload List Unneeded and verify the current results are shown.
5. Check that package status and pending removal actions still resolve correctly after switching between List
   Unneeded and List Installed.
6. Check the listing in installed-only metadata fallback mode.
   Protected or install-only packages in the results must never be assumed safe to remove.
   The daemon still decides the resolved transaction.

## Multi-version package browsing checks

Use these checks after changes to Latest only, package queries, package table display, or pending action identity:

### Package rows

Run Search and List Packages with Latest only enabled, then repeat with it disabled.
The compact view shows one row per package name and architecture.
The all-version view shows distinct NEVRAs but hides duplicate repository copies of the same NEVRA.
Older repository versions must show `Older in repository`.

### Package actions

Intermediate newer versions can be inspected but cannot be marked for upgrade.
The newest available candidate remains the only normal upgrade target.
A downgrade must use the exact selected NEVRA.
Removing or reinstalling one installed NEVRA must not change pending actions for other installed
versions of the same package.
List Installed, List Unneeded, List Upgradable, Upgrade All and Mark Listed Upgrades must ignore Latest only.
Check that normal upgrade behavior is unchanged.

### Install-only packages

Mark two distinct exact versions of an install-only package, such as a kernel, for installation.
Marking the same exact NEVRA twice must not create a duplicate pending action.
Switch Latest only on and off and verify that the exact installs do not turn into upgrades or downgrades.
Unmark must remove the exact pending action rather than changing its type.
With both versions marked, the preview must contain both exact NEVRAs.
