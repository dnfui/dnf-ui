# Development

This document covers local build, Docker, and RPM packaging commands for **DNF UI**.

## Native build

Fedora build dependencies are listed in [fedora-native-dependencies.txt](fedora-native-dependencies.txt).

Install them with:

```sh
./utils/install_fedora_dependencies.sh
```

Meson handles the real build and install logic.
The `Makefile` is a thin task runner for the common developer commands.

To use the project Git hooks in this checkout:

```sh
make setup-hooks
```

To fetch upstream DNF5 source for local API reference:

```sh
make dnf5-source
```

The checkout is written to `external/dnf5`, which is ignored by Git.

Build and run:

```sh
make && ./dnfui
```

Build and run a release build:

```sh
FINAL=y make && ./dnfui
```

Run the Meson setup directly:

```sh
meson setup build/debug --prefix /usr --libexecdir libexec
meson compile -C build/debug
./build/debug/src/dnfui
```

To enable debug tracing when building or running the tests:

```sh
DEBUG_TRACE=y make test
```

If RPM Fusion metadata prevents the GTK development package from installing, retry without those repositories:

```sh
sudo dnf --disablerepo='rpmfusion*' install gtk4-devel
```

## Memory allocator

On glibc systems, the GUI sets a default limit of two allocation arenas before starting GTK.
Benchmarks showed lower peak resident memory with little change in package query durations.
Explicit `MALLOC_ARENA_MAX` or `glibc.malloc.arena_max` settings take precedence over this application default.
For example, run with glibc's automatic arena limit to compare memory usage:

```sh
MALLOC_ARENA_MAX=0 ./dnfui
```

The backend CLI and test executables retain their existing allocator settings.

## Backend CLI probe

The source tree includes a small developer CLI for testing the backend without starting the GTK application.
It is not installed by the RPM.

Build it natively:

```sh
make dnfui-backend-cli
./dnfui-backend-cli search bash
```

Open a Docker shell with the CLI built and ready:

```sh
make dockercli
```

The Docker CLI target builds under `/tmp/dnfui-build`, starts a container system bus for dnf5daemon commands, and opens
a shell with `dnfui-backend-cli` available.

Read-only libdnf commands:

```sh
dnfui-backend-cli search bash
dnfui-backend-cli list-installed bash
dnfui-backend-cli list-packages --all-versions
NEVRA="$(dnfui-backend-cli search --exact bash | awk 'NR == 1 { print $1 }')"
dnfui-backend-cli details "$NEVRA"
```

Read-only daemon probes (the CLI can preview transactions, but it doesn't apply them):

```sh
dnfui-backend-cli list-upgrades
dnfui-backend-cli repos list
dnfui-backend-cli preview install cowsay
dnfui-backend-cli preview-upgrade-all
```

**These commands change repository configuration** through dnf5daemon.
Run them in a container or on a disposable test system:

```sh
dnfui-backend-cli repos enable REPO_ID
dnfui-backend-cli repos disable REPO_ID
```

The GUI self-protection check is process-specific, so the development CLI does not represent the GUI rule that blocks
**DNF UI** from removing or replacing itself.

## Native transaction testing

For native Polkit testing from the source tree, build the app and run it as a regular desktop user:

```sh
make
./dnfui
```

dnf5daemon handles authorization when you apply a transaction.
A desktop Polkit prompt may appear if authentication is required and an authentication agent is available.

Choose a safe test package in a disposable Fedora environment.
See [Testing](testing.md#common-commands).

## Docker

[Docker](https://www.docker.com/) is the default container runtime.
The container targets also support [Podman](https://podman.io/) by setting `CONTAINER_RUNTIME=podman`.
The Make targets retain their Docker names for both runtimes.

Running the application in a container is useful for testing and developing without affecting the host system.

Build the development image:

```sh
make dockersetup
```

Build the development image with Podman:

```sh
CONTAINER_RUNTIME=podman make dockersetup
```

Run the application in a container:

```sh
make dockerrun
```

Run the application in Docker with networking disabled:

```sh
make dockerrunoffline
```

Run the application in Docker with networking disabled and an empty repo cache:

```sh
make dockerruncoldoffline
```

For local GitHub Actions checks, see [gh-act](https://github.com/nektos/gh-act).

## Heaptrack

On Fedora, install Heaptrack and record heap allocations locally as a regular user:

```sh
sudo dnf install heaptrack
make heaptrack
```

To record using the development container:

```sh
make dockersetup
make dockerheaptrack
```

Both targets use a debug build with AddressSanitizer disabled.
Docker uses the normal GUI and dnf5daemon setup.
Native profiling uses the host repositories and system daemon.
Reproduce the workload, then close the application normally to finish the recording.

Each run writes a compressed Heaptrack recording and `report.txt` under `build/heaptrack/run.*`.
The report includes peak allocations, allocation counts, temporary allocations, and allocations still live at exit.
For a graphical analysis, open the compressed recording in `heaptrack_gui` on the host.

Heaptrack adds runtime overhead, so measure normal query timings and RSS separately with
`make run` or `make dockerrun`.

## RPM packaging

Fedora RPM packaging is included for this application.

| Build                  | Native      | Docker            |
| ---------------------- | ----------- | ----------------- |
| Source RPM             | `make srpm` | `make dockersrpm` |
| Binary and source RPMs | `make rpm`  | `make dockerrpm`  |

Artifacts are written under `./rpmbuild/`.

The RPM uses `dnf-ui.spec`.
The source tarball includes files tracked by Git.
The Docker RPM targets use the Fedora development image and write to the same `rpmbuild/` directory.

Run `rpmlint` on the source RPM and binary RPMs:

```sh
rpmlint dnf-ui-latest.src.rpm rpmbuild/RPMS/*/*.rpm
```

To check that the package builds without depending on files or packages from your own system, rebuild the generated
source RPM in an isolated Fedora build environment with `mock`:

```sh
mock -r fedora-rawhide-x86_64 --rebuild dnf-ui-latest.src.rpm
```

Use a different `-r` value if you want to build for another Fedora release or architecture.
If Mock needs group access, follow the [Mock setup guide](https://rpm-software-management.github.io/mock/#setup).
**Do not add untrusted accounts to the `mock` group.** It grants elevated access.

## Docker GDB

Run the app under GDB in the development container:

```sh
make dockergdb
```

Stop the GDB container if it is still running:

```sh
make dockergdbstop
```

The Docker GDB target starts a system bus in the container and checks that dnf5daemon can be
activated before launching GDB.
