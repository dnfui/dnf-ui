// -----------------------------------------------------------------------------
// src/ui/details/package_details_state.cpp
// Reset and cancel details requests independently of the main window
// -----------------------------------------------------------------------------
#include "ui/details/package_details_state.hpp"

#include "i18n.hpp"
#include "ui/details/package_details_view.hpp"

void
PackageDetailsRequestState::clear_loaded_nevras()
{
  files_loaded_nevra.clear();
  deps_loaded_nevra.clear();
  changelog_loaded_nevra.clear();
}

void
PackageDetailsRequestState::clear_package_ids()
{
  details_query_nevra.clear();
  changelog_query_nevra.clear();
  clear_loaded_nevras();
}

// -----------------------------------------------------------------------------
// Reset the details panel after repopulating the main package view.
// -----------------------------------------------------------------------------
void
package_details_reset_details_view(PackageDetailsRequestState &requests, PackageDetailsView &view)
{
  requests.clear_package_ids();
  package_details_view_set_status_text(view, nullptr);
  package_details_view_show_info_message(view, _("Select a package for details."));
  package_details_view_show_files_message(view, _("Select an installed package to view its file list."));
  package_details_view_show_dependencies(view, _("Select a package to view dependencies."));
  gtk_text_buffer_set_text(view.changelog_buffer, _("Select a package to view its changelog."), -1);
}

// -----------------------------------------------------------------------------
// Clear selection-specific presentation but keep the displayed text.
// -----------------------------------------------------------------------------
void
package_details_clear_selected_package_state(PackageDetailsRequestState &requests, PackageDetailsView &view)
{
  requests.clear_package_ids();
  package_details_view_clear_requirement_links(view);
  package_details_view_clear_info_header(view);
  package_details_view_set_status_text(view, nullptr);
}

// -----------------------------------------------------------------------------
// Cancel a request and release the reference held by the controller.
// -----------------------------------------------------------------------------
static void
cancel_request(GCancellable *&cancellable)
{
  if (cancellable) {
    g_cancellable_cancel(cancellable);
    g_object_unref(cancellable);
    cancellable = nullptr;
  }
}

// -----------------------------------------------------------------------------
// Stop active details requests without changing the worker completion count.
// -----------------------------------------------------------------------------
void
package_details_cancel_active_load(PackageDetailsRequestState &requests)
{
  cancel_request(requests.package_details_cancellable);
  cancel_request(requests.package_files_cancellable);
  cancel_request(requests.package_deps_cancellable);
  cancel_request(requests.package_changelog_cancellable);
}

// -----------------------------------------------------------------------------
// EOF
// -----------------------------------------------------------------------------
