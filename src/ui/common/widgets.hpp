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

// -----------------------------------------------------------------------------
// Details panel and current selection state
// -----------------------------------------------------------------------------
struct PackageResultsWidgets {
  GtkPaned *inner_paned = nullptr;
  PackageDetailsView details;
  std::string selected_nevra;
};

// -----------------------------------------------------------------------------
// Top-level window close state shared by the main app and widget controllers
// -----------------------------------------------------------------------------
struct MainWindowState {
  // Allow the next window close after the user confirms discarding pending changes.
  bool allow_close_with_pending = false;
  // Prevent opening multiple quit-confirmation dialogs for the same pending state.
  bool pending_quit_dialog_open = false;
  // Keep the main window locked while repository changes are being applied.
  bool repository_apply_in_progress = false;
  // Passive bottom-bar label used for quiet startup backend status.
  GtkLabel *backend_warmup_label = nullptr;
  // Persistent top-of-window cue shown while DNF has updates ready for reboot.
  GtkWidget *prepared_updates_banner = nullptr;
  // Ignore status replies superseded by a newer check or a confirmed state change.
  uint64_t prepared_updates_revision = 0;
  // Passive bottom-bar label showing how long the last package query took.
  GtkLabel *query_duration_label = nullptr;
  // Idle source for backend warm up, zero once the callback starts.
  guint backend_warmup_source_id = 0;
  // Cancellable owned by the startup backend warm up task.
  GCancellable *backend_warmup_cancellable = nullptr;
  // Set when the main window is being destroyed.
  bool destroyed = false;
};

// -----------------------------------------------------------------------------
// Shared widget state passed between controller modules
// -----------------------------------------------------------------------------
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

// -----------------------------------------------------------------------------
// EOF
// -----------------------------------------------------------------------------
