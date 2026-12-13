// -----------------------------------------------------------------------------
// src/ui/transaction/pending_transaction_state.hpp
// Pending transaction state model
//
// Keeps marked package actions and pending transaction widgets separate from the top-level widget state.
// -----------------------------------------------------------------------------
#pragma once

#include <string>
#include <vector>

#include <gtk/gtk.h>

#include "transaction/pending_action.hpp"
#include "ui/transaction/failed_apply_refresh_state.hpp"

struct PendingTransactionState {
  bool preview_request_in_progress = false;
  bool confirmation_dialog_open = false;
  bool apply_in_progress = false;
  // Remember which actions the selection permits while temporary operation restrictions disable the buttons.
  bool selection_can_install = false;
  bool selection_can_remove = false;
  bool selection_can_reinstall = false;
  // Remember whether the prepared preview came from Upgrade All rather than the pending action list.
  bool preview_upgrade_all = false;
  bool preview_requires_offline = false;
  FailedApplyRefreshState failed_apply_refresh_state = FailedApplyRefreshState::IDLE;
  std::vector<PendingAction> actions;
  // Own the prepared daemon session until the preview is discarded or Apply takes ownership.
  std::string preview_transaction_path;
};

struct PendingTransactionWidgets {
  GtkButton *install_button = nullptr;
  GtkButton *remove_button = nullptr;
  GtkButton *reinstall_button = nullptr;
  GtkButton *upgrade_all_button = nullptr;
  GtkButton *mark_listed_upgrades_button = nullptr;
  GtkButton *apply_button = nullptr;
  GtkButton *clear_pending_button = nullptr;
  GtkLabel *pending_count_label = nullptr;
};
