// -----------------------------------------------------------------------------
// failed_apply_refresh_state.cpp
// State transitions for refreshing package data after a failed live Apply.
// -----------------------------------------------------------------------------
#include "ui/transaction/failed_apply_refresh_state.hpp"

FailedApplyRefreshAction
failed_apply_refresh_after_rebuild(FailedApplyRefreshState &state, bool success, bool query_active)
{
  if (state != FailedApplyRefreshState::REBUILDING) {
    return FailedApplyRefreshAction::NONE;
  }

  // Cancelling a query does not immediately clear its active request. Wait for its completion before continuing.
  if (query_active) {
    state = success ? FailedApplyRefreshState::WAITING_FOR_QUERY : FailedApplyRefreshState::WAITING_AFTER_FAILURE;
    return FailedApplyRefreshAction::NONE;
  }

  if (success) {
    state = FailedApplyRefreshState::RELOADING;
    return FailedApplyRefreshAction::RELOAD;
  }

  state = FailedApplyRefreshState::IDLE;
  return FailedApplyRefreshAction::FINISH;
}

FailedApplyRefreshAction
failed_apply_refresh_after_query(FailedApplyRefreshState &state)
{
  switch (state) {
  case FailedApplyRefreshState::WAITING_FOR_QUERY:
    state = FailedApplyRefreshState::RELOADING;
    return FailedApplyRefreshAction::RELOAD;
  // After a failed rebuild, finish without reloading. After a reload, the new query has finished.
  case FailedApplyRefreshState::WAITING_AFTER_FAILURE:
  case FailedApplyRefreshState::RELOADING:
    state = FailedApplyRefreshState::IDLE;
    return FailedApplyRefreshAction::FINISH;
  default:
    return FailedApplyRefreshAction::NONE;
  }
}

FailedApplyRefreshAction
failed_apply_refresh_after_reload_start(FailedApplyRefreshState &state, bool query_active)
{
  if (state != FailedApplyRefreshState::RELOADING || query_active) {
    return FailedApplyRefreshAction::NONE;
  }

  state = FailedApplyRefreshState::IDLE;
  return FailedApplyRefreshAction::FINISH;
}
