// SPDX-License-Identifier: MIT
// Graphical user interface for DNF
// Inspired by Synaptic
#include "app.hpp"

#include <cstdlib>

#ifdef __GLIBC__
#include "logging.hpp"

#include <malloc.h>
#include <string_view>

static void
configure_malloc_arenas()
{
  // Preserve explicit arena limits so developers and users can override the default.
  if (std::getenv("MALLOC_ARENA_MAX")) {
    return;
  }
  if (const char *tunables = std::getenv("GLIBC_TUNABLES")) {
    const std::string_view settings(tunables);
    if (settings.starts_with("glibc.malloc.arena_max=") ||
        settings.find(":glibc.malloc.arena_max=") != std::string_view::npos) {
      return;
    }
  }

  // NOTE: Two arenas reduce heap retention with little measured impact on package query times.
  if (mallopt(M_ARENA_MAX, 2) == 0) {
    dnfui_log(DnfuiLogLevel::WARNING, "Could not set the malloc arena limit.");
  }
}
#endif

int
main(int argc, char *argv[])
{
#ifdef __GLIBC__
  configure_malloc_arenas();
#endif
  return app_run_dnfui(argc, argv);
}
