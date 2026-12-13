#!/usr/bin/env bash
# SPDX-License-Identifier: MIT

# Shared GUI options for normal runs and GDB. The caller provides color_print
# and passes the resulting argument arrays to the container runtime.
# shellcheck disable=SC2034
configure_gui_theme_and_locale() {
  # Optional GTK theme override for Docker UI testing:
  THEME_OPTS=()
  case "$THEME_MODE" in
  "" | "default")
    color_print "$FMT_BLUE" "*** GTK theme: default ***"
    ;;
  "dark")
    color_print "$FMT_BLUE" "*** GTK theme: dark ***"
    THEME_OPTS=(-e GTK_THEME=Adwaita:dark)
    ;;
  "light")
    color_print "$FMT_BLUE" "*** GTK theme: light ***"
    THEME_OPTS=(-e GTK_THEME=Adwaita)
    ;;
  *)
    color_print "$FMT_RED" "*** Invalid THEME value: $THEME_MODE. Use dark, light, or default. ***"
    exit 1
    ;;
  esac

  # Pass locale variables through so the Docker app target can test translations:
  LOCALE_OPTS=()
  for locale_var in LANG LANGUAGE LC_ALL; do
    if [ -n "${!locale_var:-}" ]; then
      LOCALE_OPTS+=(-e "$locale_var=${!locale_var}")
    fi
  done
}

configure_gui_display() {
  # Detect Wayland or X11:
  if [ "${XDG_SESSION_TYPE:-}" = "wayland" ] && [ -n "${WAYLAND_DISPLAY:-}" ]; then
    color_print "$FMT_BLUE" "*** Wayland detected ***"
    # GTK needs access to the host compositor socket to display the window.
    DISPLAY_OPTS=(
      -e WAYLAND_DISPLAY="$WAYLAND_DISPLAY"
      -e XDG_RUNTIME_DIR="$XDG_RUNTIME_DIR"
      -v "$XDG_RUNTIME_DIR/$WAYLAND_DISPLAY:$XDG_RUNTIME_DIR/$WAYLAND_DISPLAY"
    )
  else
    color_print "$FMT_BLUE" "*** X11 detected ***"
    if [ "$CONTAINER_RUNTIME" = "docker" ]; then
      # Grant local X server access, including the Docker container.
      xhost +local:docker >/dev/null 2>&1 || true
    fi
    DISPLAY_OPTS=(
      -e DISPLAY="${DISPLAY:-}"
      -v /tmp/.X11-unix:/tmp/.X11-unix
    )
  fi
}
