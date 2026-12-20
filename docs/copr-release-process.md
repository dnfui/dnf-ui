# **DNF UI** COPR release process

This document describes how to build, test, publish, and update the `dnf-ui` COPR package.
GitHub Actions builds the release RPM and publishes the source RPM to the
[**DNF UI** COPR project](https://copr.fedorainfracloud.org/coprs/erikmn/dnf-ui/).
Don't upload the same release by hand as well.

## Release a new app version

1. Set the same version in [meson.build](../meson.build) and [dnf-ui.spec](../dnf-ui.spec).
   Set RPM `Release:` back to `1%{?dist}` and add a user-facing entry at the top of `%changelog`.
2. Commit both files with the subject `Update to X.Y.Z` and no body.
   Push the bump to `main` and make sure CI passes on that commit, including the RPM job.
   Run [the local package checks](#check-the-package-locally) before tagging.
3. Tag the exact commit that passed, then push **only that tag**.
   Replace `X.Y.Z` and `BUMP_COMMIT` before running these commands:

   ```sh
   git tag -a X.Y.Z -m "Release X.Y.Z" BUMP_COMMIT
   git push origin refs/tags/X.Y.Z
   ```

4. Open [Release RPM](https://github.com/dnfui/dnf-ui/actions/workflows/release-rpm.yml)
   and [Publish COPR](https://github.com/dnfui/dnf-ui/actions/workflows/publish-copr.yml) in GitHub Actions.
   Check the runs for your tag.
   Open the build URL in the COPR job log and verify that **every enabled target** succeeded.
   A green CI run on `main` doesn't tell you whether COPR built the release.

Both release workflows check that the tag, Meson version and RPM version match.
On a disposable Fedora system, follow the [README install steps](../README.md#install-from-copr) for a clean install,
or run `sudo dnf upgrade dnf-ui` if COPR is already enabled.
Check the installed version with `rpm -q dnf-ui`, then open `dnfui`.
If the release changes transactions, check a preview and Apply with a safe test package on that system.

## Rebuild the RPM without changing the app version

If you only need to fix the RPM build, leave the Meson and RPM versions alone and increment the spec's `Release:`.
For example, `0.12.0-2` is the second RPM revision of app version `0.12.0`, not a new app version or Git tag.
Add a changelog entry for the packaging change.
Don't move a published tag or upload another public build with the same version and release.
DNF needs a higher RPM version or revision to offer an update.

Commit the packaging fix first, then test the source RPM and [submit it manually](#submit-a-build-manually).
After the COPR build passes, verify that an existing install can upgrade to it.

## Check the package locally

The SRPM helper reads tracked files from the working tree, including uncommitted changes.
Test from a clean checkout of the commit you intend to release.
See [RPM packaging](development.md#rpm-packaging) for Mock setup.
From the repository root, build the source RPM and check it and the spec with `rpmlint`:

```sh
make srpm
rpmlint dnf-ui.spec "$(readlink -f dnf-ui-latest.src.rpm)"
```

Rebuild it with Mock for the current and previous supported Fedora releases.
Use the Fedora release and architecture in the Mock profile name, and include other affected COPR targets.
For example, to check Fedora 44 on x86_64:

```sh
mock -r fedora-44-x86_64 --rebuild dnf-ui-latest.src.rpm
```

Only submit after the local builds pass.

## Submit a build manually

Use this for an RPM-only rebuild or when a manual upload is needed to recover a release.
If nothing reached COPR and the tag is fine, fix the problem (for example, an expired secret) and rerun the job.
A rerun still builds from the tag. It won't pick up a spec or test fix committed later.
If the fix needs a new commit, [build a new RPM revision](#rebuild-the-rpm-without-changing-the-app-version).
If COPR already has a build for that version and release, check it before submitting anything else.

Install `copr-cli` and create the config directory if needed:

```sh
mkdir -p ~/.config
chmod 700 ~/.config
```

Copy the generated config from the [COPR API page](https://copr.fedorainfracloud.org/api/) into `~/.config/copr`.
Run `chmod 600 ~/.config/copr` and check that `copr-cli whoami` reports `erikmn`.
Keep the config out of Git.
Renew it from the API page when the token expires.

Once the local package checks pass, run from the repository root:

```sh
copr-cli build dnf-ui dnf-ui-latest.src.rpm
```

Open the build URL printed by the command to check each target.
Ctrl+C stops the local wait, not the build.

## Set up automatic publishing

The COPR project already exists.
Manage its build targets on the [project page](https://copr.fedorainfracloud.org/coprs/erikmn/dnf-ui/).
The GitHub workflow needs the repository secrets `COPR_LOGIN`, `COPR_USERNAME` and `COPR_TOKEN`.
It writes a temporary COPR config inside the build container.
Don't commit the config or put its contents in logs.
