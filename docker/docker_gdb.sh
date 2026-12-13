#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -e

# Docker GDB server wrapper for VS Code debugging.
# It uses the same dnf5daemon system bus setup as the normal Docker run target.

FMT_RED=$(printf '\033[31m')
FMT_BLUE=$(printf '\033[34m')
FMT_RESET=$(printf '\033[0m')

color_print() {
  local color="$1"
  shift
  echo -e "${color}$*${FMT_RESET}"
}

IMAGE_NAME="dnfui-dev"
CONTAINER_NAME="dnfui-gdb"
THEME_MODE="${THEME:-default}"
CACHE_VOLUME_NAME="${CACHE_VOLUME_NAME:-dnfui-repo-cache}"
GDB_WAIT_TIMEOUT="${GDB_WAIT_TIMEOUT:-120}"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck disable=SC1091
. "$SCRIPT_DIR/container_runtime.sh"
PROJECT_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
HOST_DIR="$PROJECT_ROOT"

# shellcheck source=gui_options.sh source-path=SCRIPTDIR
. "$SCRIPT_DIR/gui_options.sh"

configure_gui_theme_and_locale
configure_gui_display

if ! container_image_exists "$IMAGE_NAME"; then
  color_print "$FMT_RED" "$(container_missing_image_message)"
  exit 1
fi

if "$CONTAINER_RUNTIME" container inspect "$CONTAINER_NAME" >/dev/null 2>&1; then
  "$CONTAINER_RUNTIME" stop "$CONTAINER_NAME" >/dev/null 2>&1 || true
fi

"$CONTAINER_RUNTIME" run --rm -d \
  --name "$CONTAINER_NAME" \
  --init \
  --cap-add=SYS_PTRACE \
  --security-opt seccomp=unconfined \
  -w /workspace \
  "${DISPLAY_OPTS[@]}" \
  "${THEME_OPTS[@]}" \
  "${LOCALE_OPTS[@]}" \
  --device /dev/dri \
  -e GSETTINGS_BACKEND=memory \
  -e FINAL \
  -e ASAN \
  -e DEBUG_TRACE \
  -v "$HOST_DIR:/workspace" \
  -v "$CACHE_VOLUME_NAME:/var/cache/libdnf5" \
  "$IMAGE_NAME" \
  bash /workspace/docker/docker_gdb_inner.sh

echo "*** Docker GDB server container started: $CONTAINER_NAME ***"

# NOTE: VS Code validates the remote program path as soon as the pre-launch task
# returns. Wait until the container has built the app and gdbserver is ready.
waited=0
while [ "$waited" -lt "$GDB_WAIT_TIMEOUT" ]; do
  if ! "$CONTAINER_RUNTIME" container inspect "$CONTAINER_NAME" >/dev/null 2>&1; then
    color_print "$FMT_RED" "*** Docker GDB container exited before gdbserver started. ***"
    "$CONTAINER_RUNTIME" logs "$CONTAINER_NAME" 2>/dev/null || true
    exit 1
  fi

  if "$CONTAINER_RUNTIME" logs "$CONTAINER_NAME" 2>&1 | grep -q "Listening on port 2345"; then
    echo "*** Docker GDB server is listening on port 2345. ***"
    echo "*** VS Code can now attach through DEBUG DOCKER. ***"
    exit 0
  fi

  sleep 1
  waited=$((waited + 1))
done

color_print "$FMT_RED" "*** Timed out waiting for Docker GDB server. ***"
"$CONTAINER_RUNTIME" logs "$CONTAINER_NAME" 2>/dev/null || true
"$CONTAINER_RUNTIME" stop "$CONTAINER_NAME" >/dev/null 2>&1 || true
exit 1
