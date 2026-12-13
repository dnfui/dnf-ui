// -----------------------------------------------------------------------------
// src/ui/package_query/package_query_state.hpp
// Package query state model
//
// Keeps the non-widget state for search, package listing, cancellation, and reload handling.
// Widget pointers stay in the top-level widget state.
// -----------------------------------------------------------------------------
#pragma once

#include "dnf_backend/dnf_backend.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <gio/gio.h>

enum class PackageListRequestKind {
  NONE,
  SEARCH,
  LIST_INSTALLED,
  LIST_UNNEEDED,
  LIST_PACKAGES,
  LIST_UPGRADEABLE,
  LIST_PENDING
};

struct ActivePackageListRequest {
  // Holds a reference to the active request's cancellable, including while cancellation is pending.
  GCancellable *cancellable = nullptr;
  uint64_t id = 0;
  // Identifies the button that currently shows Stop.
  PackageListRequestKind kind = PackageListRequestKind::NONE;

  // IMPORTANT: A completion from an older request must not reset the controls of a newer one.
  bool matches(uint64_t request_id, PackageListRequestKind request_kind) const
  {
    return id == request_id && kind == request_kind;
  }
};

// Requirements that are file paths need a file ownership search, not just a search of package provides.
inline DnfBackendSearchMode
package_query_mode_for_requirement(const std::string &requirement)
{
  if (!requirement.empty() && requirement.front() == '/') {
    return DnfBackendSearchMode::FILES;
  }
  return DnfBackendSearchMode::PROVIDES;
}

enum class DisplayedPackageQueryKind {
  NONE,
  SEARCH,
  LIST_INSTALLED,
  LIST_UNNEEDED,
  LIST_PACKAGES,
  LIST_UPGRADEABLE,
  LIST_PENDING
};

struct DisplayedPackageQueryState {
  DisplayedPackageQueryKind kind = DisplayedPackageQueryKind::NONE;
  std::string search_term;
  bool search_in_description = false;
  bool exact_match = false;
  bool latest_only = true;
  DnfBackendSearchMode mode = DnfBackendSearchMode::PACKAGES;
};

// A compact row can show installed package details and the available update together.
inline bool
displayed_package_query_uses_compact_rows(const DisplayedPackageQueryState &displayed)
{
  if (displayed.kind == DisplayedPackageQueryKind::LIST_UPGRADEABLE) {
    return true;
  }

  if (displayed.kind == DisplayedPackageQueryKind::SEARCH ||
      displayed.kind == DisplayedPackageQueryKind::LIST_PACKAGES) {
    return displayed.latest_only;
  }

  return false;
}

// In views that combine versions or list only installed packages, show upgrade marks on the installed row too.
inline bool
displayed_package_query_projects_upgrade_actions(const DisplayedPackageQueryState &displayed)
{
  if (displayed.kind == DisplayedPackageQueryKind::LIST_INSTALLED ||
      displayed.kind == DisplayedPackageQueryKind::LIST_UNNEEDED ||
      displayed.kind == DisplayedPackageQueryKind::LIST_UPGRADEABLE) {
    return true;
  }

  if (displayed.kind == DisplayedPackageQueryKind::SEARCH ||
      displayed.kind == DisplayedPackageQueryKind::LIST_PACKAGES) {
    return displayed.latest_only;
  }

  return false;
}

// Even in an all-version search, an installed row may offer the upgrade button without showing the upgrade mark.
inline bool
displayed_package_query_allows_installed_upgrade_action(const DisplayedPackageQueryState &displayed)
{
  return displayed.kind == DisplayedPackageQueryKind::SEARCH ||
      displayed.kind == DisplayedPackageQueryKind::LIST_INSTALLED ||
      displayed.kind == DisplayedPackageQueryKind::LIST_UNNEEDED ||
      displayed.kind == DisplayedPackageQueryKind::LIST_PACKAGES ||
      displayed.kind == DisplayedPackageQueryKind::LIST_UPGRADEABLE;
}

inline bool
displayed_package_query_uses_exact_available_rows(const DisplayedPackageQueryState &displayed)
{
  if (displayed.kind == DisplayedPackageQueryKind::SEARCH ||
      displayed.kind == DisplayedPackageQueryKind::LIST_PACKAGES) {
    return !displayed.latest_only;
  }

  return false;
}

// When showing individual versions, let the user install a specific kernel or other installonly package.
inline bool
displayed_package_query_uses_exact_installonly_actions(const DisplayedPackageQueryState &displayed)
{
  return displayed_package_query_uses_exact_available_rows(displayed);
}

struct PackageQueryState {
  ActivePackageListRequest active_request;
  // Cancelled detail workers still count until they finish because they may be using backend metadata.
  unsigned int active_details_requests = 0;
  bool clear_base_release_pending = false;
  std::unique_ptr<GCancellable, decltype(&g_object_unref)> clear_base_release_cancel { nullptr, g_object_unref };
  uint64_t next_package_list_request_id = 1;
  // Keep the displayed query separate from the active request so a rebuild can reload the same view.
  DisplayedPackageQueryState displayed_query;
  // Preserve the selected NEVRA during a reload. An empty value means there is no selection to restore.
  std::string reload_selected_nevra;
  // Refresh the upgrade button count when conflicting operations finish, without reloading the table.
  bool upgrade_indicator_refresh_pending = false;

  // A new query may need the metadata that Clear was about to release.
  void cancel_clear_base_release()
  {
    clear_base_release_pending = false;
    if (clear_base_release_cancel) {
      g_cancellable_cancel(clear_base_release_cancel.get());
      clear_base_release_cancel.reset();
    }
  }

  void request_clear_base_release()
  {
    cancel_clear_base_release();
    clear_base_release_cancel.reset(g_cancellable_new());
    clear_base_release_pending = true;
  }

  // IMPORTANT: Defer metadata release until the list and detail workers have finished.
  // Otherwise, a cancelled worker could load metadata again after Clear.
  // Keep our cancellable reference so a new query can cancel a release that has already been scheduled.
  // The caller must take its own reference for the release task.
  GCancellable *take_clear_base_release_request()
  {
    if (!clear_base_release_pending || active_request.cancellable || active_details_requests != 0) {
      return nullptr;
    }

    clear_base_release_pending = false;
    return clear_base_release_cancel.get();
  }
};
