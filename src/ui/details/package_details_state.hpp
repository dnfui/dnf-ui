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
  std::string details_query_nevra;
  std::string changelog_query_nevra;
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

// -----------------------------------------------------------------------------
// Clear request IDs and selection-specific presentation without replacing displayed text.
// -----------------------------------------------------------------------------
void package_details_clear_selected_package_state(PackageDetailsRequestState &requests, PackageDetailsView &view);

// -----------------------------------------------------------------------------
// Clear request IDs and replace the details panel content with empty-state messages.
// -----------------------------------------------------------------------------
void package_details_reset_details_view(PackageDetailsRequestState &requests, PackageDetailsView &view);

// -----------------------------------------------------------------------------
// Cancel active requests. Workers are counted until their completion callbacks run.
// -----------------------------------------------------------------------------
void package_details_cancel_active_load(PackageDetailsRequestState &requests);

// -----------------------------------------------------------------------------
// EOF
// -----------------------------------------------------------------------------
