// -----------------------------------------------------------------------------
// src/ui/details/package_details_state.hpp
// Request state owned by the package details controller
// -----------------------------------------------------------------------------
#pragma once

#include <gio/gio.h>

#include <string>

struct PackageDetailsView;

// The window keeps this state alive until its background tasks have completed.
struct PackageDetailsRequestState {
  // The information, files and dependencies may describe the installed package while the changelog uses the update.
  std::string details_query_nevra;
  std::string changelog_query_nevra;
  // Remember successful loads so switching tabs does not fetch the same content again.
  std::string files_loaded_nevra;
  std::string deps_loaded_nevra;
  std::string changelog_loaded_nevra;
  GCancellable *package_details_cancellable = nullptr;
  GCancellable *package_files_cancellable = nullptr;
  GCancellable *package_deps_cancellable = nullptr;
  GCancellable *package_changelog_cancellable = nullptr;

  void clear_loaded_nevras();
  void clear_package_ids();
};

// On loss of selection, disable selection-specific controls and links but keep the existing details readable.
void package_details_clear_selected_package_state(PackageDetailsRequestState &requests, PackageDetailsView &view);

// Use after replacing the package list without restoring a selection. Old details no longer belong to the list.
void package_details_reset_details_view(PackageDetailsRequestState &requests, PackageDetailsView &view);

// IMPORTANT: Cancellation does not mean the workers have stopped using backend metadata.
// Keep counting them until completion.
void package_details_cancel_active_load(PackageDetailsRequestState &requests);
