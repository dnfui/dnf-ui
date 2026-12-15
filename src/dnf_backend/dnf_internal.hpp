// SPDX-License-Identifier: MIT
// Shared helpers for backend implementations and tests.
// UI code must use dnf_backend.hpp instead.
#pragma once

#include "dnf_backend/dnf_backend.hpp"

#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <gio/gio.h>

#include <libdnf5/base/base.hpp>
#include <libdnf5/rpm/package_query.hpp>
#include <libdnf5/transaction/transaction_item_reason.hpp>

namespace dnf_backend_internal {

// Collect exact package identities for capability or file searches before filtering package rows.
// File searches fail if a populated repository lacks file lists.
std::set<std::string> collect_matching_nevras(libdnf5::Base &base,
                                              const std::string &pattern,
                                              GCancellable *cancellable,
                                              DnfBackendSearchMode mode);

// Keep rows, exact NEVRAs and name and architecture lookups together for publication as one installed snapshot.
// IMPORTANT: Publish only after a complete, uncancelled installed scan.
struct InstalledQueryResult {
  std::vector<PackageRow> rows;
  std::set<std::string> nevras;
  std::map<std::string, PackageRow> rows_by_name_arch;
};

struct AvailableViewRows {
  std::vector<PackageRow> rows;
  // Newest matching row for annotation of installed packages.
  std::map<std::string, size_t> newest_visible_index_by_name_arch;
  // Newest available version regardless of search filters, used to identify upgrade candidates.
  std::map<std::string, std::string> newest_available_nevras_by_name_arch;
  std::map<std::string, size_t> row_index_by_nevra;
};

using AvailableRowsProvider = std::function<std::map<std::string, PackageRow>(GCancellable *)>;

PackageInstallReason package_install_reason_from_libdnf(libdnf5::transaction::TransactionItemReason reason);

// Copy package data into a plain value for use outside the libdnf5 Base lock.
PackageRow
make_package_row(const libdnf5::rpm::Package &pkg,
                 PackageRepoCandidateRelation repo_candidate_relation = PackageRepoCandidateRelation::UNKNOWN);

bool package_query_cancelled(GCancellable *cancellable);

// Use DNF's installonly configuration rather than maintaining a separate list of package names.
std::set<std::string> collect_installonly_nevras(libdnf5::Base &base, GCancellable *cancellable);

// The caller supplies the Base so related queries use the same locked package data.
// Reuse installonly NEVRAs collected from that Base.
// Return the newest matching row per name and architecture from the latest available versions.
std::map<std::string, PackageRow>
collect_available_rows_by_name_arch(libdnf5::Base &base,
                                    GCancellable *cancellable,
                                    const std::set<std::string> &installonly_nevras,
                                    const DnfBackendSearchOptions &search_options,
                                    const std::string *pattern = nullptr,
                                    const std::set<std::string> *matching_nevras = nullptr);
// Collect installed rows and both lookup tables together, applying the search filter when supplied.
// When requested, also collect the complete installed snapshot during the same scan.
InstalledQueryResult collect_installed_rows(libdnf5::Base &base,
                                            GCancellable *cancellable,
                                            const std::set<std::string> &installonly_nevras,
                                            const DnfBackendSearchOptions &search_options,
                                            const std::string *pattern = nullptr,
                                            const std::set<std::string> *matching_nevras = nullptr,
                                            InstalledQueryResult *full_snapshot = nullptr);

// Collect only exact installed NEVRAs with a repository copy.
std::set<std::string> collect_available_installed_nevras(libdnf5::Base &base,
                                                         GCancellable *cancellable,
                                                         const InstalledQueryResult &installed);

// Update reinstall availability in both collections without changing the newest installed version lookup.
void annotate_installed_result_with_exact_available_nevras(InstalledQueryResult &installed,
                                                           const std::set<std::string> &available_nevras);

// IMPORTANT: Call only with a successful candidate lookup. A missing candidate becomes NONE, not UNKNOWN.
void annotate_installed_row_with_repo_candidate(PackageRow &installed_row,
                                                const std::map<std::string, PackageRow> &available_rows);
// Leave installed rows usable when the repository lookup fails.
// Keep the existing newest installed row lookup consistent with the annotated rows.
void annotate_installed_result_with_repo_candidates_best_effort(InstalledQueryResult &installed,
                                                                GCancellable *cancellable,
                                                                const AvailableRowsProvider &available_rows_provider);
// Deduplicate exact NEVRAs and track visible candidates for the supplied installed packages.
void add_available_view_row(AvailableViewRows &rows, PackageRow row, const InstalledQueryResult *installed = nullptr);
// Keep one row per exact NEVRA, including installed versions absent from the available view.
std::vector<PackageRow> visible_rows_from_available_view(AvailableViewRows available_rows,
                                                         const InstalledQueryResult &installed,
                                                         bool repo_metadata_available);
// Keep one row per name and architecture, retaining installed versions newer than the visible candidate.
std::vector<PackageRow> visible_rows_from_maps(std::map<std::string, PackageRow> available_rows,
                                               const std::map<std::string, PackageRow> &installed_rows,
                                               bool repo_metadata_available);

// Find the installed packages that own the running executable using the caller's Base.
std::set<std::string> collect_self_protected_package_names(libdnf5::Base &base);
// IMPORTANT: Release the Base lock before publishing a complete installed scan under g_installed_mutex.
// Return true only if installed identities or protected names changed, not for metadata changes.
// Throws BaseOperationCancelled if cancellation is observed before publication.
bool publish_installed_snapshot(InstalledQueryResult installed,
                                std::set<std::string> protected_names,
                                GCancellable *cancellable = nullptr);
// Same locking and return contract as publish_installed_snapshot.
// Preserve previous reinstall availability only for the same installed NEVRA.
bool publish_local_installed_snapshot(InstalledQueryResult installed, std::set<std::string> protected_names);

// IMPORTANT: Release the Base lock before updating reinstall availability. Keep installed identities unchanged.
void update_installed_reinstall_availability(const std::set<std::string> &package_names,
                                             const std::set<std::string> &available_nevras);

} // namespace dnf_backend_internal
