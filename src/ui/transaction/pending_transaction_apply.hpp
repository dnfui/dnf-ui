// -----------------------------------------------------------------------------
// pending_transaction_apply.hpp
// Pending transaction preview and apply helpers
//
// Owns the UI side of preparing a service preview, applying it, and refreshing
// package state after the service finishes.
// -----------------------------------------------------------------------------
#pragma once

struct MainWindowUiState;

// Check daemon state without blocking GTK or replacing the current status message.
void pending_transaction_refresh_prepared_updates_indicator(MainWindowUiState *widgets);

// Ask for confirmation before removing the stored offline transaction. Leave pending marks intact.
void pending_transaction_discard_prepared_updates(MainWindowUiState *widgets);

// Release the preview session asynchronously. Does not release a session already owned by Apply.
void pending_transaction_invalidate_service_preview(MainWindowUiState *widgets);
const char *pending_transaction_preview_busy_message();
bool pending_transaction_preview_is_busy(MainWindowUiState *widgets);
const char *pending_transaction_apply_busy_message();
// Treat failed live Apply recovery as busy until package data has been refreshed or cleared.
bool pending_transaction_apply_is_busy(MainWindowUiState *widgets);

// Return true and explain the restriction in the status bar when marks or previews cannot be changed.
bool pending_transaction_report_busy(MainWindowUiState *widgets);

// Notify recovery even when the completed package query was cancelled.
void pending_transaction_on_package_query_finished(MainWindowUiState *widgets);
