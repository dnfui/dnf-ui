// -----------------------------------------------------------------------------
// src/ui/package_table/package_table_status.hpp
// Package table status rendering helpers
// -----------------------------------------------------------------------------
#pragma once

#include "dnf_backend/dnf_backend.hpp"
#include "transaction/pending_action.hpp"
#include "ui/package_table/package_table_view.hpp"
#include "ui/transaction/pending_transaction_action_rows.hpp"

#include <gtk/gtk.h>
#include <optional>

const char *package_table_status_text(PackageInstallState state);

const char *package_table_status_text_for_resolved_row(const PackageTableRow &row,
                                                       const PendingTransactionActionRows &action_rows,
                                                       bool exact_available_rows);

// Match marks using the supplied action rows. Leave out_type unchanged if no mark matches.
bool package_table_pending_action_for_resolved_row(const PackageTableStatusContext &context,
                                                   const PackageTableRow &row,
                                                   const PendingTransactionActionRows &action_rows,
                                                   PendingAction::Type &out_type);

const char *package_table_pending_action_status_text(PendingAction::Type action_type,
                                                     PackageInstallState install_state);

// Describe the stored mark without inferring a new action from the current package state.
const char *package_table_pending_view_status_text(const PendingAction &action);

const char *package_table_pending_action_css_class_for_type(PendingAction::Type action_type);

void package_table_update_resolved_status_icon(GtkImage *image,
                                               PackageInstallState install_state,
                                               std::optional<PendingAction::Type> pending_action);

void package_table_clear_status_css(GtkWidget *cell);
void package_table_clear_pending_action_css(GtkWidget *cell);

// Reuse the resolved action so the badge and row color describe the same pending mark.
void package_table_apply_resolved_status_label(GtkWidget *cell,
                                               const PackageTableStatusContext &context,
                                               const PackageTableRow &row,
                                               const PendingTransactionActionRows &action_rows,
                                               const char *text,
                                               std::optional<PendingAction::Type> pending_action);
