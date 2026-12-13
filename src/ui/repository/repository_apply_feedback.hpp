// -----------------------------------------------------------------------------
// repository_apply_feedback.hpp
// Repository Apply status messages
// -----------------------------------------------------------------------------
#pragma once

struct RepositoryApplyResult;

// Report what happened to the requested repository changes.
const char *repository_view_window_status_for_result(const RepositoryApplyResult &result);

// Report whether package data is usable and whether the repository changes were confirmed.
const char *repository_view_main_status_for_result(const RepositoryApplyResult &result);

const char *repository_view_main_status_color_for_result(const RepositoryApplyResult &result);
