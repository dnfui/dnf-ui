#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -e

# Run the RPM build inside the container with the host user's ownership.
case "${1:-}" in
keep-id)
  mkdir -p "$HOME"
  bash -lc "$BUILD_SCRIPT"
  ;;
matching-user)
  # Docker normally starts as root. Create a matching user inside the container
  # so files written into the bind mount keep the host user ownership.
  if ! getent group "$HOST_GID" >/dev/null; then
    groupadd -g "$HOST_GID" dnfui-builder
  fi

  BUILDER_GROUP="$(getent group "$HOST_GID" | cut -d: -f1)"

  if ! getent passwd "$HOST_UID" >/dev/null; then
    useradd -u "$HOST_UID" -g "$BUILDER_GROUP" -M -d "$HOME" -s /bin/bash dnfui-builder
  fi

  BUILDER_USER="$(getent passwd "$HOST_UID" | cut -d: -f1)"

  mkdir -p "$HOME"
  chown "$HOST_UID:$HOST_GID" "$HOME"

  runuser -u "$BUILDER_USER" -- env HOME="$HOME" bash -lc "$BUILD_SCRIPT"
  ;;
*)
  echo "*** Invalid container build user mode. ***" >&2
  exit 1
  ;;
esac
