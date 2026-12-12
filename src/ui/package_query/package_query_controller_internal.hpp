// -----------------------------------------------------------------------------
// package_query_controller_internal.hpp
// Shared helpers for package query controller files
//
// Shared declarations for the query controls, worker callbacks and controller.
// -----------------------------------------------------------------------------
#pragma once

#include "dnf_backend/dnf_backend.hpp"
#include "ui/package_query/package_query_state.hpp"

#include <cstdint>
#include <memory>
#include <string>

#include <gio/gio.h>

struct MainWindowUiState;

void package_query_set_displayed_query_kind(MainWindowUiState *widgets, DisplayedPackageQueryKind kind);

// Keep the view kind when clearing stale upgrade rows. Return false if another view is displayed.
bool package_query_clear_displayed_upgradeable_table(MainWindowUiState *widgets);

void package_query_set_displayed_search_query(MainWindowUiState *widgets,
                                              const std::string &term,
                                              bool search_in_description,
                                              bool exact_match,
                                              bool latest_only,
                                              DnfBackendSearchMode mode);

void package_query_set_displayed_list_packages_query(MainWindowUiState *widgets, bool latest_only);

void package_query_finish_results_refresh(MainWindowUiState *widgets);

void package_query_clear_duration_label(MainWindowUiState *widgets);
void package_query_show_duration_label(MainWindowUiState *widgets, const char *title, gint64 started_at_us);

bool package_query_has_active_package_list_request(const MainWindowUiState *widgets);

void package_query_refresh_upgrade_indicator(MainWindowUiState *widgets);

// Request an upgrade count refresh without reloading the package table.
void package_query_start_upgrade_indicator_refresh(MainWindowUiState *widgets);
// Retry a deferred count refresh when conflicting work finishes.
void package_query_maybe_start_upgrade_indicator_refresh(MainWindowUiState *widgets);

// Take a reference to the cancellable for the active request.
void package_query_begin_package_list_request(MainWindowUiState *widgets,
                                              GCancellable *c,
                                              uint64_t request_id,
                                              PackageListRequestKind kind);

// Ignore completions from requests that no longer own the controls.
void
package_query_end_package_list_request(MainWindowUiState *widgets, uint64_t request_id, PackageListRequestKind kind);

// Request cancellation without making the controls available for another query.
// The matching completion callback restores the controls.
void package_query_cancel_active_package_list_request(MainWindowUiState *widgets);

void package_query_start_list_installed_task(MainWindowUiState *widgets, bool unneeded_only = false);
void package_query_start_list_packages_task(MainWindowUiState *widgets, const DnfBackendSearchOptions &options);
void package_query_start_list_upgradeable_task(MainWindowUiState *widgets);
void package_query_start_search_task(MainWindowUiState *widgets,
                                     const std::string &term,
                                     const std::string &cache_key,
                                     uint64_t generation,
                                     uint64_t cache_epoch,
                                     const DnfBackendSearchOptions &search_options);
void package_query_start_list_pending_task(MainWindowUiState *widgets);

// The release task takes its own cancellable reference so the caller need not retain one for the task.
void package_query_drop_cached_base_async(GCancellable *cancellable = nullptr, bool trim_when_empty = false);

// Called after Clear and on worker completion to schedule a deferred metadata release.
void package_query_maybe_release_base_after_clear(MainWindowUiState *widgets);
