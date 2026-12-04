// src/dnf_backend/dnf_backend.hpp
// Public libdnf5 backend facade
//
// This header is the app-facing package-data contract for the libdnf5 integration.
// It keeps libdnf5 package types out of the GTK controller layer by exposing value models.
// The implementation owns rpmdb and repo queries, EVR comparison, installed-state answers, and package details.
//
// UI callers use BaseManager separately when they need backend lifecycle coordination.
// Helpers under the internal backend header are private implementation details for backend files.
#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <gio/gio.h>

enum class BaseRepoState;

// -----------------------------------------------------------------------------
// libdnf5 backend helpers
// -----------------------------------------------------------------------------
// Structured package metadata used by the GTK presentation layer.
// Keeps the full NEVRA for internal selection and transactions while exposing
// friendlier fields for list and column-based views. The repo candidate relation
// describes how the installed row compares to the newest visible repo-backed
// candidate for the same name and architecture tuple:
//   UNKNOWN: repo relation was not checked or could not be resolved
//   NONE: no visible repo candidate exists for that name and architecture tuple
//   SAME: installed and visible repo candidate resolve to the same EVR
//   NEWER: the visible repo candidate is newer than the installed row
//   OLDER: the installed row is newer than the visible repo candidate
// -----------------------------------------------------------------------------
enum class PackageRepoCandidateRelation {
  UNKNOWN,
  NONE,
  SAME,
  NEWER,
  OLDER,
};

// -----------------------------------------------------------------------------
// Backend-owned install reason for installed packages.
// This keeps package origin visible to the UI without exposing libdnf5
// enums directly through the presentation model. Available-only rows keep
// UNKNOWN because the install reason is meaningful only for installed packages.
// -----------------------------------------------------------------------------
enum class PackageInstallReason {
  UNKNOWN,
  DEPENDENCY,
  USER,
  CLEAN,
  WEAK_DEPENDENCY,
  GROUP,
  EXTERNAL,
};

struct PackageRepoCandidate {
  // These fields are set only when an installed row has a visible repository candidate.
  std::string nevra {};
  std::string epoch {};
  std::string version {};
  std::string release {};
  std::string repo {};
  // True when the installed row candidate is also the newest available repo row.
  bool is_newest_available = false;
};

struct PackageRow {
  std::string nevra;
  std::string name;
  std::string epoch;
  std::string version;
  std::string release;
  std::string arch;
  std::string repo;
  std::string summary;
  std::optional<std::uint64_t> install_size;
  PackageInstallReason install_reason = PackageInstallReason::UNKNOWN;
  PackageRepoCandidateRelation repo_candidate_relation = PackageRepoCandidateRelation::UNKNOWN;
  std::shared_ptr<const PackageRepoCandidate> repo_candidate {};
  // True when the exact installed NEVRA represented by this row is available from an enabled repository.
  bool repo_candidate_exact_available = false;
  // True only for the newest available repo row for this package name and architecture.
  bool is_newest_available = false;
  // True for packages matching DNF's installonly configuration.
  bool installonly = false;

  void set_repo_candidate(PackageRepoCandidate candidate)
  {
    repo_candidate = std::make_shared<const PackageRepoCandidate>(std::move(candidate));
  }

  // libdnf EVR comparison adapter.
  const std::string &get_epoch() const
  {
    return epoch;
  }
  const std::string &get_version() const
  {
    return version;
  }
  const std::string &get_release() const
  {
    return release;
  }
  // -----------------------------------------------------------------------------
  // Return the package identity key used for name and architecture lookups.
  // -----------------------------------------------------------------------------
  std::string name_arch_key() const
  {
    return name + "\n" + arch;
  }

  // -----------------------------------------------------------------------------
  // Return the user-visible version and release string.
  // -----------------------------------------------------------------------------
  std::string display_version() const
  {
    if (version.empty()) {
      return release;
    }
    if (release.empty()) {
      return version;
    }
    return version + "-" + release;
  }
};

// -----------------------------------------------------------------------------
// Backend-owned install state so the UI can reason about package actions
// without depending on libdnf5 headers or EVR comparison details.
// These values are presentation-oriented and may depend on repo relation
// being known for the visible row.
// -----------------------------------------------------------------------------
enum class PackageInstallState {
  AVAILABLE,
  UPGRADEABLE,
  DOWNGRADEABLE,
  INSTALLED,
  LOCAL_ONLY,
  INSTALLED_NEWER_THAN_REPO,
};

struct InstalledPackageResolution {
  PackageInstallState state = PackageInstallState::AVAILABLE;
  bool exact_installed = false;
  // Newest installed row for the same package name and architecture, if one exists.
  bool has_installed_row = false;
  bool self_protected = false;
  PackageRow installed_row;
  // True when any architecture of this package name is installed.
  bool has_installed_name = false;
};

// -----------------------------------------------------------------------------
// Read-only transaction history model.
// The UI uses this to inspect past package changes without depending on
// libdnf5 transaction classes.
// -----------------------------------------------------------------------------
enum class TransactionHistoryAction {
  INSTALL,
  UPGRADE,
  DOWNGRADE,
  REINSTALL,
  REMOVE,
  REPLACED,
  REASON_CHANGE,
  OTHER,
};

struct TransactionHistoryPackageRow {
  int64_t transaction_id = 0;
  int64_t started_at = 0;
  bool succeeded = false;
  TransactionHistoryAction action = TransactionHistoryAction::OTHER;
  std::string package_id;
  std::string name;
  std::string repo;
  std::string description;
};

struct TransactionHistoryCursor {
  size_t row_offset = 0;

  // -----------------------------------------------------------------------------
  // Return the cursor for one one-based page number.
  // -----------------------------------------------------------------------------
  static TransactionHistoryCursor for_page(size_t page, size_t rows_per_page)
  {
    TransactionHistoryCursor cursor;
    if (page > 1 && rows_per_page > 0) {
      cursor.row_offset = (page - 1) * rows_per_page;
    }
    return cursor;
  }

  // -----------------------------------------------------------------------------
  // Return the one-based page number for this cursor.
  // -----------------------------------------------------------------------------
  size_t page(size_t rows_per_page) const
  {
    if (rows_per_page == 0) {
      return 1;
    }
    return (row_offset / rows_per_page) + 1;
  }
};

enum class TransactionHistoryResultFilter {
  ALL,
  OK,
  FAILED,
};

struct TransactionHistoryFilter {
  std::string package_text;
  bool exact_match = false;
  std::string detail_text;
  int64_t from = 0;
  int64_t to = std::numeric_limits<int64_t>::max();
  bool action_filter_enabled = false;
  std::set<TransactionHistoryAction> actions;
  TransactionHistoryResultFilter result = TransactionHistoryResultFilter::ALL;
};

struct TransactionHistoryPage {
  std::vector<TransactionHistoryPackageRow> rows;
  TransactionHistoryCursor next_cursor;
  bool has_more = false;
};

class TransactionHistoryQuery;

enum class PackageDetailsContext {
  INSTALLED_CONTEXT,
  SELECTED_VERSION,
};

// -----------------------------------------------------------------------------
// Convert one transaction history action to user-facing text.
// -----------------------------------------------------------------------------
std::string dnf_backend_transaction_history_action_to_string(TransactionHistoryAction action);

// -----------------------------------------------------------------------------
// Create one reusable transaction history query for an applied filter.
// -----------------------------------------------------------------------------
std::shared_ptr<TransactionHistoryQuery>
dnf_backend_create_transaction_history_query(const TransactionHistoryFilter &filter, GCancellable *cancellable);

// -----------------------------------------------------------------------------
// Return one page from a reusable transaction history query.
// Rows found while advancing through history remain available to later page requests.
// -----------------------------------------------------------------------------
TransactionHistoryPage dnf_backend_list_transaction_history_page(const std::shared_ptr<TransactionHistoryQuery> &query,
                                                                 TransactionHistoryCursor cursor,
                                                                 size_t max_package_rows,
                                                                 GCancellable *cancellable);

#ifdef DNFUI_BUILD_TESTS
// -----------------------------------------------------------------------------
// Return true when one history text value matches the same case-insensitive filter used by history searches.
// -----------------------------------------------------------------------------
bool dnf_backend_history_text_matches_filter_for_tests(const std::string &text, const std::string &filter_text);

// -----------------------------------------------------------------------------
// Return true when a package name matches the history package filter.
// -----------------------------------------------------------------------------
bool dnf_backend_history_package_matches_filter_for_tests(const std::string &name,
                                                          const TransactionHistoryFilter &filter);

// -----------------------------------------------------------------------------
// Return the libdnf5 package-name glob for a history filter when available.
// -----------------------------------------------------------------------------
std::optional<std::string> dnf_backend_history_package_name_glob_for_tests(const TransactionHistoryFilter &filter);

// -----------------------------------------------------------------------------
// Return one page from rows already discovered by a history query.
// -----------------------------------------------------------------------------
TransactionHistoryPage
dnf_backend_transaction_history_page_for_tests(const std::vector<TransactionHistoryPackageRow> &rows,
                                               bool scan_complete,
                                               TransactionHistoryCursor cursor,
                                               size_t max_package_rows);
#endif

// -----------------------------------------------------------------------------
// Search modes used by backend package queries.
// -----------------------------------------------------------------------------
enum class DnfBackendSearchMode { PACKAGES, PROVIDES, FILES };

// -----------------------------------------------------------------------------
// Search flags used by backend search queries.
// Each search request carries its own options so worker tasks do not depend on
// mutable global checkbox state.
// -----------------------------------------------------------------------------
struct DnfBackendSearchOptions {
  bool search_in_description = false;
  bool exact_match = false;
  // Keep the current one-row-per-package view unless the caller asks for exact versions.
  bool latest_only = true;
  DnfBackendSearchMode mode = DnfBackendSearchMode::PACKAGES;
};

// -----------------------------------------------------------------------------
// Refresh the installed-package snapshot used by the UI for exact-installed
// checks, installed rows, upgrade-state classification, and self-protection.
// Returns true when installed identities or self-protected package names changed.
// -----------------------------------------------------------------------------
bool dnf_backend_refresh_installed_snapshot();

// -----------------------------------------------------------------------------
// Refresh the installed-package snapshot without discarding the cached shared Base.
// This is for passive startup checks that should not undo backend warmup.
// -----------------------------------------------------------------------------
bool dnf_backend_refresh_installed_snapshot_preserving_cached_base();

// -----------------------------------------------------------------------------
// Resolve installed-package state for one visible row from one installed snapshot.
// -----------------------------------------------------------------------------
InstalledPackageResolution dnf_backend_resolve_installed_package(const PackageRow &row);

// -----------------------------------------------------------------------------
// Return the default package-table sort priority for one package state.
// Lower values sort first and keep installed rows ahead of repo-only rows.
// -----------------------------------------------------------------------------
int dnf_backend_get_install_state_sort_rank(PackageInstallState state);

// -----------------------------------------------------------------------------
// Convert one backend-owned install reason to user-facing text.
// -----------------------------------------------------------------------------
std::string dnf_backend_install_reason_to_string(PackageInstallReason reason);

// -----------------------------------------------------------------------------
// Compare two RPM epoch and version groups using the same rules as DNF.
// -----------------------------------------------------------------------------
int dnf_backend_compare_epoch_version_text(const std::string &left_epoch,
                                           const std::string &left_version,
                                           const std::string &right_epoch,
                                           const std::string &right_version);

// -----------------------------------------------------------------------------
// Compare two RPM version strings using the same segment rules as DNF.
// -----------------------------------------------------------------------------
int dnf_backend_compare_rpm_version_text(const std::string &left, const std::string &right);

// -----------------------------------------------------------------------------
// Return true when a package name belongs to the running GUI package.
// Uses the current installed snapshot. Callers refresh that snapshot when needed.
// -----------------------------------------------------------------------------
bool dnf_backend_is_self_protected_package_name(const std::string &name);

// -----------------------------------------------------------------------------
// Return true when one transaction spec targets the running GUI package
// and must be rejected before the transaction is previewed or applied.
// -----------------------------------------------------------------------------
bool dnf_backend_is_self_protected_transaction_spec(const std::string &spec);

// -----------------------------------------------------------------------------
// Query all installed packages through the shared Base, with installed-only fallback when repository metadata is
// unavailable. Repo relation is added only as an optional extra when possible.
// -----------------------------------------------------------------------------
std::vector<PackageRow> dnf_backend_get_installed_package_rows_interruptible(GCancellable *cancellable);

// -----------------------------------------------------------------------------
// List installed packages no longer required by user-installed packages.
// This is a read-only query, not an autoremove transaction.
// -----------------------------------------------------------------------------
std::vector<PackageRow> dnf_backend_get_unneeded_package_rows_interruptible(GCancellable *cancellable);

// -----------------------------------------------------------------------------
// Query the merged browse view shown by "List Packages".
// -----------------------------------------------------------------------------
std::vector<PackageRow> dnf_backend_get_browse_package_rows_interruptible(const DnfBackendSearchOptions &search_options,
                                                                          GCancellable *cancellable);

// -----------------------------------------------------------------------------
// Return available package metadata for exact daemon-selected NEVRAs.
// This does not decide which packages are upgrades.
// -----------------------------------------------------------------------------
std::vector<PackageRow>
dnf_backend_get_available_package_metadata_by_nevras_interruptible(const std::vector<std::string> &nevras,
                                                                   GCancellable *cancellable);

// -----------------------------------------------------------------------------
// Refresh exact reinstall availability for installed packages named by daemon upgrade targets.
// -----------------------------------------------------------------------------
void dnf_backend_refresh_reinstall_availability_interruptible(const std::vector<std::string> &package_names,
                                                              GCancellable *cancellable);

// -----------------------------------------------------------------------------
// Search the merged browse view using one request-local option snapshot.
// -----------------------------------------------------------------------------
std::vector<PackageRow> dnf_backend_search_package_rows_interruptible(const std::string &pattern,
                                                                      const DnfBackendSearchOptions &search_options,
                                                                      GCancellable *cancellable,
                                                                      BaseRepoState *repo_state_out = nullptr);

// -----------------------------------------------------------------------------
// Return installed package rows that exactly match one NEVRA.
// -----------------------------------------------------------------------------
std::vector<PackageRow> dnf_backend_get_installed_package_rows_by_nevra(const std::string &pkg_nevra);
// -----------------------------------------------------------------------------
// Return available package rows that exactly match one NEVRA.
// -----------------------------------------------------------------------------
std::vector<PackageRow> dnf_backend_get_available_package_rows_by_nevra(const std::string &pkg_nevra);
// -----------------------------------------------------------------------------
// Return formatted package details for one NEVRA.
// -----------------------------------------------------------------------------
struct PackageInfoPresentation {
  std::string name;
  std::string summary;
  std::string common;
  std::string description;
  std::string full_text;
  size_t project_website_offset = 0;
  size_t project_website_length = 0;
};

PackageInfoPresentation
dnf_backend_get_package_info_presentation(const std::string &pkg_nevra,
                                          PackageDetailsContext context,
                                          const PackageRow *upgrade_row_override = nullptr,
                                          unsigned long long upgrade_download_size_override = 0);
std::string dnf_backend_get_package_info(const std::string &pkg_nevra);
std::string dnf_backend_get_package_info(const std::string &pkg_nevra, const PackageRow *upgrade_row_override);
std::string dnf_backend_get_package_info(const std::string &pkg_nevra,
                                         PackageDetailsContext context,
                                         const PackageRow *upgrade_row_override = nullptr);
// -----------------------------------------------------------------------------
// Return the installed file list for one NEVRA.
// The optional paths are set only when an installed file list is available.
// -----------------------------------------------------------------------------
std::string dnf_backend_get_installed_package_files(const std::string &pkg_nevra, size_t max_files_for_display = 1500);
std::string dnf_backend_get_installed_package_files(const std::string &pkg_nevra,
                                                    PackageDetailsContext context,
                                                    size_t max_files_for_display = 1500,
                                                    std::optional<std::vector<std::string>> *file_paths = nullptr);
// -----------------------------------------------------------------------------
// Return formatted dependency details for one NEVRA.
// -----------------------------------------------------------------------------
// Character offsets use zero based indexing in the formatted text.
struct PackageRequirementLink {
  int start = 0;
  int end = 0;
  std::string requirement;
};

std::string dnf_backend_get_package_deps(const std::string &pkg_nevra);
std::string dnf_backend_get_package_deps(const std::string &pkg_nevra,
                                         PackageDetailsContext context,
                                         std::vector<PackageRequirementLink> *requirement_links = nullptr);
// -----------------------------------------------------------------------------
// Return formatted changelog entries for one NEVRA.
// -----------------------------------------------------------------------------
std::string dnf_backend_get_package_changelog(const std::string &pkg_nevra);

#ifdef DNFUI_BUILD_TESTS
// -----------------------------------------------------------------------------
// Return true when the installed-package snapshot contains the exact NEVRA.
// -----------------------------------------------------------------------------
bool dnf_backend_installed_snapshot_contains_for_tests(const std::string &nevra);
// -----------------------------------------------------------------------------
// Return the number of exact NEVRA entries in the installed snapshot.
// -----------------------------------------------------------------------------
size_t dnf_backend_installed_snapshot_size_for_tests();
// -----------------------------------------------------------------------------
// Test-only hooks for cache-state setup.
// Production callers should refresh the installed snapshot from libdnf instead of mutating it directly.
// -----------------------------------------------------------------------------
void dnf_backend_testonly_clear_installed_snapshot();
// -----------------------------------------------------------------------------
// Replace the installed snapshot with test data.
// -----------------------------------------------------------------------------
void dnf_backend_testonly_replace_installed_snapshot(const std::set<std::string> &nevras);
// -----------------------------------------------------------------------------
// Replace the installed snapshot with full package rows for tests that need
// name and architecture lookups.
// -----------------------------------------------------------------------------
void dnf_backend_testonly_replace_installed_snapshot_rows(const std::vector<PackageRow> &rows);
// -----------------------------------------------------------------------------
// Publish an installed snapshot with protected package names through the normal snapshot publication path.
// -----------------------------------------------------------------------------
bool dnf_backend_testonly_publish_installed_snapshot_rows(const std::vector<PackageRow> &rows,
                                                          const std::set<std::string> &protected_names);
#endif

// -----------------------------------------------------------------------------
// EOF
// -----------------------------------------------------------------------------
