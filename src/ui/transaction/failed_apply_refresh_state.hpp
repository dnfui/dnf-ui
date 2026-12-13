// -----------------------------------------------------------------------------
// failed_apply_refresh_state.hpp
// State transitions for refreshing package data after a failed live Apply.
// -----------------------------------------------------------------------------
#pragma once

// IMPORTANT: Recovery keeps transaction actions disabled until the rebuild and any outstanding package queries have
// finished.
// WAITING_FOR_QUERY follows a successful rebuild. WAITING_AFTER_FAILURE follows a failed rebuild.
enum class FailedApplyRefreshState { IDLE, REBUILDING, WAITING_FOR_QUERY, WAITING_AFTER_FAILURE, RELOADING };

// The caller handles the returned action: reload the package view or release the recovery spinner and restrictions.
enum class FailedApplyRefreshAction { NONE, RELOAD, FINISH };

// NOTE: The rebuild and the cancelled package query can finish in either order.
// Pass the rebuild result and whether the older query is still active.
FailedApplyRefreshAction
failed_apply_refresh_after_rebuild(FailedApplyRefreshState &state, bool success, bool query_active);
// Call after clearing the active query, even if it was cancelled.
// A query finishing before the rebuild does not advance recovery.
FailedApplyRefreshAction failed_apply_refresh_after_query(FailedApplyRefreshState &state);
// Call after attempting to reload the view. An empty view may not start a query, so no completion will follow.
FailedApplyRefreshAction failed_apply_refresh_after_reload_start(FailedApplyRefreshState &state, bool query_active);
