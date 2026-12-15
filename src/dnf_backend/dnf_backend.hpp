// SPDX-License-Identifier: MIT
// Public package-data API for the UI.
// Return plain values rather than libdnf5 objects so the UI does not depend on libdnf5 package types.
// Backend lifecycle operations do not expose BaseManager or its read guards.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <gio/gio.h>

// Metadata available to a Base after loading.
// LIVE_METADATA means normal repository loading succeeded.
// CACHED_METADATA means repository metadata was loaded in cache-only mode.
// INSTALLED_ONLY means only the local rpmdb was loaded.
enum class BaseRepoState {
  LIVE_METADATA,
  CACHED_METADATA,
  INSTALLED_ONLY,
};

// Requested metadata freshness for Base rebuilds.
// NORMAL follows libdnf metadata expiration rules.
// FORCE_METADATA_CHECK expires existing repository metadata before loading repos.
enum class BaseRefreshMode {
  NORMAL,
  FORCE_METADATA_CHECK,
};

// Distinguish cancellation from a failed load or query.
class BaseOperationCancelled : public std::runtime_error {
  public:
  explicit BaseOperationCancelled(const std::string &message)
      : std::runtime_error(message)
  {
  }
};

// Text reported during repository downloads while the manager lock is held.
// IMPORTANT: Callbacks must not acquire the manager lock or update GTK widgets directly.
using BaseProgressCallback = std::function<void(const std::string &)>;

// Load metadata on demand without advancing the generation.
// Keep the cancellable alive until the call returns.
BaseRepoState dnf_backend_load_metadata(GCancellable *cancellable);

// The generation tracks successful rebuilds, not cache drops or lazy initialization.
uint64_t dnf_backend_current_generation();

// Replace the cached Base and advance the generation only after successful loading. Keep the old Base on failure.
// Keep the cancellable alive until the call returns.
BaseRepoState dnf_backend_rebuild_metadata(BaseRefreshMode refresh_mode = BaseRefreshMode::NORMAL,
                                           GCancellable *cancellable = nullptr,
                                           BaseProgressCallback progress_callback = {});

// Free cached metadata without changing the generation. The next normal query initializes the Base on demand.
// Explicit list clearing may trim free heap memory even when no Base remains.
// If cancellation is observed before the drop, leave the cached Base intact.
// Keep the cancellable alive until the call returns.
void dnf_backend_drop_cached_base(GCancellable *cancellable = nullptr, bool trim_when_empty = false);

// Compare an installed row with the newest visible repository candidate of the same name and architecture.
// UNKNOWN: no successful candidate lookup for this row.
// NONE: a successful lookup found no visible candidate.
// SAME: the installed and candidate EVRs are equal.
// NEWER: the repository candidate is newer than the installed package.
// OLDER: the repository candidate is older than the installed package.
enum class PackageRepoCandidateRelation {
  UNKNOWN,
  NONE,
  SAME,
  NEWER,
  OLDER,
};

// Backend-owned install reason. Available-only packages have UNKNOWN because they are not installed.
enum class PackageInstallReason {
  UNKNOWN,
  DEPENDENCY,
  USER,
  CLEAN,
  WEAK_DEPENDENCY,
  GROUP,
  EXTERNAL,
};

// Repository candidate associated with an installed package, separate from the installed package's own identity.
struct PackageRepoCandidate {
  std::string nevra {};
  std::string epoch {};
  std::string version {};
  std::string release {};
  std::string repo {};
  // True if this candidate is also the newest available version, regardless of search filters.
  bool is_newest_available = false;
};

// Keep the full NEVRA for selection and transactions, and separate fields for display and comparison.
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
  // Share immutable candidate metadata between copies of the package row.
  std::shared_ptr<const PackageRepoCandidate> repo_candidate {};
  // Exact installed NEVRA is available from an enabled repository, allowing Reinstall to be offered.
  bool repo_candidate_exact_available = false;
  // Newest available version of this name and architecture, independent of the search filter.
  bool is_newest_available = false;
  // Follows DNF's installonly configuration, allowing parallel installation of distinct versions.
  bool installonly = false;

  void set_repo_candidate(PackageRepoCandidate candidate)
  {
    repo_candidate = std::make_shared<const PackageRepoCandidate>(std::move(candidate));
  }

  // Getters used by libdnf5's EVR comparison without converting the row back into a package object.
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
  std::string name_arch_key() const
  {
    return name + "\n" + arch;
  }

  // Omit epoch from the display text. Full package identity remains in nevra.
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

// Describe the installed and repository versions for display. This is not a resolved transaction.
// The result can depend on whether the repository candidate relation is known.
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
  bool has_installed_row = false;
  bool self_protected = false;
  // Newest installed row of the same name and architecture. Valid when has_installed_row is true.
  PackageRow installed_row;
  // True when any architecture of this package name is installed.
  bool has_installed_name = false;
};

// Read-only history values let the UI inspect past package changes without using libdnf5 transaction objects.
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
  // Row offsets are zero-based, but page numbers start at one.
  size_t row_offset = 0;

  static TransactionHistoryCursor for_page(size_t page, size_t rows_per_page)
  {
    TransactionHistoryCursor cursor;
    if (page > 1 && rows_per_page > 0) {
      cursor.row_offset = (page - 1) * rows_per_page;
    }
    return cursor;
  }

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
  // When enabled, an empty action set matches nothing. When disabled, all actions are allowed.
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

std::string dnf_backend_transaction_history_action_to_string(TransactionHistoryAction action);

// Create a query for one applied filter on a worker thread.
// IMPORTANT: Release its last reference on a worker thread because destroying the private Base may block.
std::shared_ptr<TransactionHistoryQuery>
dnf_backend_create_transaction_history_query(const TransactionHistoryFilter &filter, GCancellable *cancellable);

// Load a page on a worker thread. Previously discovered rows remain available to later requests.
TransactionHistoryPage dnf_backend_list_transaction_history_page(const std::shared_ptr<TransactionHistoryQuery> &query,
                                                                 TransactionHistoryCursor cursor,
                                                                 size_t max_package_rows,
                                                                 GCancellable *cancellable);

#ifdef DNFUI_BUILD_TESTS
bool dnf_backend_history_text_matches_filter_for_tests(const std::string &text, const std::string &filter_text);

bool dnf_backend_history_package_matches_filter_for_tests(const std::string &name,
                                                          const TransactionHistoryFilter &filter);

std::optional<std::string> dnf_backend_history_package_name_glob_for_tests(const TransactionHistoryFilter &filter);

TransactionHistoryPage
dnf_backend_transaction_history_page_for_tests(const std::vector<TransactionHistoryPackageRow> &rows,
                                               bool scan_complete,
                                               TransactionHistoryCursor cursor,
                                               size_t max_package_rows);
#endif

enum class DnfBackendSearchMode { PACKAGES, PROVIDES, FILES };

// Capture options for each search so workers do not depend on changes to the UI controls.
struct DnfBackendSearchOptions {
  bool search_in_description = false;
  bool exact_match = false;
  // Keep one row per name and architecture by default. Otherwise keep distinct exact NEVRAs.
  bool latest_only = true;
  DnfBackendSearchMode mode = DnfBackendSearchMode::PACKAGES;
};

// Refresh from the local rpmdb and discard the cached Base.
// Return true if installed identities or self-protected names changed.
bool dnf_backend_refresh_installed_snapshot();

// Same refresh and return value, but keep the cached Base for passive startup checks.
bool dnf_backend_refresh_installed_snapshot_preserving_cached_base();

// Resolve all installed-state values from the same locked snapshot.
// IMPORTANT: Do not call while holding a Base read guard.
InstalledPackageResolution dnf_backend_resolve_installed_package(const PackageRow &row);

// Lower ranks sort first, keeping installed rows ahead of repository-only rows.
int dnf_backend_get_install_state_sort_rank(PackageInstallState state);

std::string dnf_backend_install_reason_to_string(PackageInstallReason reason);

// Compare epoch and version using RPM ordering, excluding release.
int dnf_backend_compare_epoch_version_text(const std::string &left_epoch,
                                           const std::string &left_version,
                                           const std::string &right_epoch,
                                           const std::string &right_version);

// Compare strings using RPM version ordering, without interpreting epoch or release as separate fields.
int dnf_backend_compare_rpm_version_text(const std::string &left, const std::string &right);

// Check cached protection only. Refresh installed state first if current rpmdb data is needed.
bool dnf_backend_is_self_protected_package_name(const std::string &name);

// Check transaction specs against protected package names and the rpmdb, discovering protection if needed.
// IMPORTANT: Use before previewing removal, downgrade or reinstall requests.
bool dnf_backend_is_self_protected_transaction_spec(const std::string &spec);

// List installed packages even without repository metadata. Candidate annotation is optional.
std::vector<PackageRow> dnf_backend_get_installed_package_rows_interruptible(GCancellable *cancellable);

// Read libdnf5's unneeded package list without performing an autoremove transaction.
std::vector<PackageRow> dnf_backend_get_unneeded_package_rows_interruptible(GCancellable *cancellable);

// Merge repository and installed rows, honoring the requested latest-only or exact-version view.
std::vector<PackageRow> dnf_backend_get_browse_package_rows_interruptible(const DnfBackendSearchOptions &search_options,
                                                                          GCancellable *cancellable);

// Preserve requested identities without metadata and set metadata_missing if any could not be loaded.
std::vector<PackageRow> dnf_backend_get_package_rows_by_nevras_interruptible(const std::vector<std::string> &nevras,
                                                                             GCancellable *cancellable,
                                                                             bool &metadata_missing);
// IMPORTANT: Enrich exact daemon-selected NEVRAs without choosing or substituting upgrade targets.
std::vector<PackageRow>
dnf_backend_get_available_package_metadata_by_nevras_interruptible(const std::vector<std::string> &nevras,
                                                                   GCancellable *cancellable);

// Refresh reinstall availability for the given names without replacing the installed snapshot.
void dnf_backend_refresh_reinstall_availability_interruptible(const std::vector<std::string> &package_names,
                                                              GCancellable *cancellable);

// Search using request-local options. Publish the full installed snapshot, not just matching rows.
std::vector<PackageRow> dnf_backend_search_package_rows_interruptible(const std::string &pattern,
                                                                      const DnfBackendSearchOptions &search_options,
                                                                      GCancellable *cancellable,
                                                                      BaseRepoState *repo_state_out = nullptr);

struct PackageInfoField {
  std::string label;
  std::string value;
  bool is_website = false;
};

struct PackageInfoPresentation {
  std::string name;
  std::string summary;
  std::vector<PackageInfoField> fields;
  std::string description;
  // Set when no matching package was found.
  std::string not_found_message;
};

// Package details queries throw BaseOperationCancelled if cancelled during Base acquisition.
// In installed context, describe the installed package first and show newer candidate details separately.
// Selected-version context describes the selected NEVRA.
// When showing an upgrade, prefer a supplied newer target over a locally discovered candidate.
PackageInfoPresentation dnf_backend_get_package_info_presentation(const std::string &pkg_nevra,
                                                                  PackageDetailsContext context,
                                                                  const PackageRow *upgrade_row_override = nullptr,
                                                                  unsigned long long upgrade_download_size_override = 0,
                                                                  GCancellable *cancellable = nullptr);
// Prefer the exact installed NEVRA. In installed context, fall back to the newest installed version
// of the same name and architecture.
// Return every recorded path, or nullopt when no installed file list is available.
// An empty vector means an installed package has no recorded files.
std::optional<std::vector<std::string>> dnf_backend_get_installed_package_files(const std::string &pkg_nevra,
                                                                                PackageDetailsContext context,
                                                                                GCancellable *cancellable = nullptr);
// Zero-based Unicode character offsets into the formatted text, with end exclusive.
struct PackageRequirementLink {
  int start = 0;
  int end = 0;
  std::string requirement;
};

// Prefer exact installed dependencies. In installed context, use the newest installed version
// of the same name and architecture if needed.
// Optional requirement links and heading offsets refer to characters in the returned text.
std::string dnf_backend_get_package_deps(const std::string &pkg_nevra,
                                         PackageDetailsContext context,
                                         std::vector<PackageRequirementLink> *requirement_links = nullptr,
                                         std::vector<int> *heading_offsets = nullptr,
                                         GCancellable *cancellable = nullptr);
// Read the changelog for the exact NEVRA, preferring local installed metadata.
// Throws BaseOperationCancelled if cancellation is observed.
std::string dnf_backend_get_package_changelog(const std::string &pkg_nevra, GCancellable *cancellable = nullptr);

#ifdef DNFUI_BUILD_TESTS
bool dnf_backend_installed_snapshot_contains_for_tests(const std::string &nevra);
size_t dnf_backend_installed_snapshot_size_for_tests();
// Set up deterministic installed state without reading the host rpmdb.
// IMPORTANT: Production code must refresh from libdnf5 instead.
void dnf_backend_testonly_clear_installed_snapshot();
// Seed exact identities only, clearing cached rows and protected names.
void dnf_backend_testonly_replace_installed_snapshot(const std::set<std::string> &nevras);
// Seed exact identities and rows for name and architecture lookups, clearing protected names.
void dnf_backend_testonly_replace_installed_snapshot_rows(const std::vector<PackageRow> &rows);
// Exercise normal publication, including change detection and retention of protected names.
bool dnf_backend_testonly_publish_installed_snapshot_rows(const std::vector<PackageRow> &rows,
                                                          const std::set<std::string> &protected_names);
#endif
