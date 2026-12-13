// -----------------------------------------------------------------------------
// src/ui/common/widgets.hpp
// Shared GTK widget state
//
// Groups pointers to the main window controls so split controller modules can
// cooperate without owning each other's widgets.
// -----------------------------------------------------------------------------
#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include <memory>

#include <gtk/gtk.h>

#include "dnf_backend/dnf_backend.hpp"
#include "ui/details/package_details_view.hpp"
#include "ui/details/package_details_state.hpp"
#include "ui/package_table/package_table_view.hpp"
#include "ui/package_query/package_query_state.hpp"
#include "ui/package_query/package_query_view.hpp"
#include "ui/transaction/pending_transaction_state.hpp"

struct PackageResultsWidgets {
  GtkPaned *inner_paned = nullptr;
  PackageDetailsView details;
  std::string selected_nevra;
};

struct MainWindowState {
  // Allow the close request issued after the user confirms discarding pending changes.
  bool allow_close_with_pending = false;
  // Prevent opening multiple quit-confirmation dialogs for the same pending state.
  bool pending_quit_dialog_open = false;
  // Keep the main window locked while repository changes are being applied.
  bool repository_apply_in_progress = false;
  // Report startup loading separately so it does not replace the status of the user's query.
  GtkLabel *backend_warmup_label = nullptr;
  // Keep the prepared-update notice visible independently of transient status messages.
  GtkWidget *prepared_updates_banner = nullptr;
  // Ignore status replies superseded by a newer check or a confirmed state change.
  uint64_t prepared_updates_revision = 0;
  GtkLabel *query_duration_label = nullptr;
  // Remove the scheduled startup callback on window destruction. Zero means no callback is pending.
  guint backend_warmup_source_id = 0;
  // The window retains this reference while startup loading can still be cancelled. The task has its own reference.
  GCancellable *backend_warmup_cancellable = nullptr;
  // IMPORTANT: The state may outlive the window. Completion callbacks must check this before accessing its widgets.
  bool destroyed = false;
};

// Create with shared ownership before starting background tasks. Tasks retain this state, not the GTK widgets.
struct MainWindowUiState : std::enable_shared_from_this<MainWindowUiState> {
  PackageQueryView query;
  PackageResultsWidgets results;
  PackageDetailsRequestState details_requests;
  PendingTransactionWidgets transaction_widgets;
  PendingTransactionState transaction_state;
  PackageQueryState query_state;
  PackageTableView table { query_state.displayed_query, transaction_state.actions };
  MainWindowState window_state;
};
