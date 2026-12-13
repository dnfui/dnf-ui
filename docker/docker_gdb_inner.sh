#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -e

# Build the app in the container, start dnf5daemon, and run gdbserver.

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"

export DNFUI_MESON_BUILD_ROOT="/tmp/dnfui-build"
BUILD_DIR="$("$PROJECT_ROOT/utils/meson_build.sh" build-dir)"
APP_BIN="$BUILD_DIR/src/dnfui"
# shellcheck disable=SC1091
. "$PROJECT_ROOT/docker/system_bus.sh"

echo "*** Building app for GDB ***"
"$PROJECT_ROOT/utils/meson_build.sh" app
meson compile -C "$BUILD_DIR" dnf-ui-gmo

# Install only the translation catalogs because the application runs from the build tree.
meson install -C "$BUILD_DIR" --no-rebuild --tags i18n

if [ ! -x "$APP_BIN" ]; then
  echo "*** Missing runtime file: $APP_BIN ***" >&2
  exit 1
fi

echo "*** Starting system bus for dnf5daemon Docker GDB testing ***"
start_system_bus
trap stop_system_bus EXIT

echo "*** Checking dnf5daemon D-Bus activation ***"
gdbus introspect --system --dest org.rpm.dnf.v0 --object-path /org/rpm/dnf/v0 >/dev/null

echo "*** Starting GDB server on port 2345 ***"
gdbserver :2345 "$APP_BIN"
