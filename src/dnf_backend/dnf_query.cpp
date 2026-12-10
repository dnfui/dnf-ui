// -----------------------------------------------------------------------------
// src/dnf_backend/dnf_query.cpp
// Package row query and merge helpers
//
// Owns browse, search, installed-list, and exact-NEVRA row lookups. The query
// layer reads libdnf5 package data under a caller-local Base read lock and only
// publishes installed-package cache state after a complete uncancelled scan.
// -----------------------------------------------------------------------------
#include "dnf_backend/dnf_internal.hpp"

#include "dnf_backend/base_manager.hpp"
#include "debug_trace.hpp"
#include "i18n.hpp"

#include <algorithm>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <fnmatch.h>
#include <gio/gio.h>

#include <libdnf5/base/base.hpp>
#include <libdnf5/conf/const.hpp>
#include <libdnf5/repo/repo_query.hpp>
#include <libdnf5/rpm/nevra.hpp>
#include <libdnf5/rpm/package_query.hpp>
#include <libdnf5/utils/patterns.hpp>

namespace dnf_backend_internal {

// -----------------------------------------------------------------------------
// Keep the newest row for one package name and architecture tuple.
// -----------------------------------------------------------------------------
static void
remember_newest_row(std::map<std::string, PackageRow> &rows_by_name_arch, const PackageRow &row)
{
  auto [it, inserted] = rows_by_name_arch.emplace(row.name_arch_key(), row);
  if (!inserted && libdnf5::rpm::evrcmp(row, it->second) > 0) {
    it->second = row;
  }
}

// -----------------------------------------------------------------------------
// Return each package name once.
// Repo annotation only needs candidates for names present in the selected rows.
// -----------------------------------------------------------------------------
static std::vector<std::string>
package_names_from_rows(const std::vector<PackageRow> &package_rows)
{
  std::set<std::string> names;
  for (const auto &row : package_rows) {
    names.insert(row.name);
  }

  return { names.begin(), names.end() };
}

// -----------------------------------------------------------------------------
// Fold UTF-8 package search text before comparing it against libdnf5 metadata fields.
// This keeps manual name and description matching aligned with GTK's
// case-insensitive text handling for non-ASCII package summaries.
// -----------------------------------------------------------------------------
static std::string
utf8_casefold_copy(const std::string &text)
{
  char *folded = g_utf8_casefold(text.c_str(), -1);
  std::string result = folded ? folded : "";
  g_free(folded);
  return result;
}

// -----------------------------------------------------------------------------
// Return true when the user search term asks for shell-style name matching.
// Exact search stays literal, so wildcard characters only matter in normal search.
// -----------------------------------------------------------------------------
static bool
search_pattern_uses_wildcards(const std::string &pattern)
{
  return pattern.find('*') != std::string::npos || pattern.find('?') != std::string::npos;
}

// -----------------------------------------------------------------------------
// Match folded package text against the folded search term.
// Normal search is substring based unless the term contains wildcard characters.
// -----------------------------------------------------------------------------
static bool
search_text_matches_pattern(const std::string &text_lower, const std::string &pattern_lower, bool use_wildcards)
{
  if (use_wildcards) {
    return fnmatch(pattern_lower.c_str(), text_lower.c_str(), 0) == 0;
  }

  return text_lower.find(pattern_lower) != std::string::npos;
}

// -----------------------------------------------------------------------------
// Return true when one package matches the active search term using the same
// name and description flag semantics as the main UI search controls.
// Summary text is included with description search because it is shown as package
// descriptive text in the table.
// -----------------------------------------------------------------------------
static bool
package_matches_search(const libdnf5::rpm::Package &pkg,
                       const std::string &pattern_lower,
                       const DnfBackendSearchOptions &search_options,
                       const std::set<std::string> *matching_nevras)
{
  if (search_options.mode != DnfBackendSearchMode::PACKAGES) {
    return matching_nevras && matching_nevras->count(pkg.get_nevra()) > 0;
  }

  std::string name = utf8_casefold_copy(pkg.get_name());
  if (search_options.exact_match) {
    return name == pattern_lower;
  }

  const bool use_wildcards = search_pattern_uses_wildcards(pattern_lower);
  if (search_text_matches_pattern(name, pattern_lower, use_wildcards)) {
    return true;
  }

  if (!search_options.search_in_description) {
    return false;
  }

  std::string summary = utf8_casefold_copy(pkg.get_summary());
  if (search_text_matches_pattern(summary, pattern_lower, use_wildcards)) {
    return true;
  }

  std::string description = utf8_casefold_copy(pkg.get_description());
  return search_text_matches_pattern(description, pattern_lower, use_wildcards);
}

// -----------------------------------------------------------------------------
// Resolve capability or file matches before merging installed and repository rows.
// -----------------------------------------------------------------------------
std::set<std::string>
collect_matching_nevras(libdnf5::Base &base,
                        const std::string &pattern,
                        GCancellable *cancellable,
                        DnfBackendSearchMode mode)
{
  // File searches must report incomplete metadata rather than missing matches.
  if (mode == DnfBackendSearchMode::FILES) {
    libdnf5::repo::RepoQuery repositories(base);
    repositories.filter_enabled(true);
    repositories.filter_type(libdnf5::repo::Repo::Type::AVAILABLE);
    for (auto repo : repositories) {
      if (package_query_cancelled(cancellable)) {
        return {};
      }
      if (!repo->get_metadata_path(libdnf5::METADATA_TYPE_FILELISTS).empty()) {
        continue;
      }

      libdnf5::rpm::PackageQuery packages(base);
      packages.filter_repo_id(std::vector<std::string> { repo->get_id() });
      if (!packages.empty()) {
        throw std::runtime_error(
            _("File search needs file lists that are unavailable in the cached repository metadata."));
      }
    }
  }

  std::set<std::string> matches;
  const auto cmp =
      libdnf5::utils::is_glob_pattern(pattern.c_str()) ? libdnf5::sack::QueryCmp::GLOB : libdnf5::sack::QueryCmp::EQ;
  auto collect = [&](libdnf5::rpm::PackageQuery &query) {
    for (auto pkg : query) {
      if (package_query_cancelled(cancellable)) {
        return;
      }
      matches.insert(pkg.get_nevra());
    }
  };

  if (mode == DnfBackendSearchMode::PROVIDES) {
    libdnf5::rpm::PackageQuery provides(base);
    provides.filter_provides(std::vector<std::string> { pattern }, cmp);
    collect(provides);
  }

  // Match file names without requiring callers to know their directories.
  // Absolute paths retain their exact or wildcard semantics.
  if (mode == DnfBackendSearchMode::FILES && !pattern.empty()) {
    const bool absolute_path = pattern.front() == '/';
    const std::string file_pattern = absolute_path ? pattern : "*/" + pattern;
    libdnf5::rpm::PackageQuery files(base);
    files.filter_file(std::vector<std::string> { file_pattern }, absolute_path ? cmp : libdnf5::sack::QueryCmp::GLOB);
    collect(files);
  }

  return package_query_cancelled(cancellable) ? std::set<std::string> {} : matches;
}

// -----------------------------------------------------------------------------
// Return exact package IDs matching DNF's installonly package configuration.
// -----------------------------------------------------------------------------
static std::set<std::string>
collect_installonly_nevras(libdnf5::Base &base, GCancellable *cancellable)
{
  std::set<std::string> installonly_nevras;

  libdnf5::rpm::PackageQuery query(base);
  query.filter_installonly();

  for (auto pkg : query) {
    if (package_query_cancelled(cancellable)) {
      installonly_nevras.clear();
      return installonly_nevras;
    }

    installonly_nevras.insert(pkg.get_nevra());
  }

  return installonly_nevras;
}

// -----------------------------------------------------------------------------
// Convert one libdnf package and attach installonly state from the current Base snapshot.
// -----------------------------------------------------------------------------
static PackageRow
make_package_row_with_installonly(const libdnf5::rpm::Package &pkg,
                                  PackageRepoCandidateRelation repo_candidate_relation,
                                  const std::set<std::string> &installonly_nevras)
{
  PackageRow row = make_package_row(pkg, repo_candidate_relation);
  row.installonly = installonly_nevras.count(row.nevra) > 0;
  return row;
}

// -----------------------------------------------------------------------------
// Collect the newest visible repo candidate for each name and architecture tuple.
// When a search term is provided, apply the same name and description filtering
// as the main search flow before deduplicating the results.
// -----------------------------------------------------------------------------
std::map<std::string, PackageRow>
collect_available_rows_by_name_arch(libdnf5::Base &base,
                                    GCancellable *cancellable,
                                    const DnfBackendSearchOptions &search_options,
                                    const std::string *pattern,
                                    const std::set<std::string> *matching_nevras)
{
  libdnf5::rpm::PackageQuery query(base);
  query.filter_available();
  query.filter_latest_evr();

  const std::string pattern_lower = pattern ? utf8_casefold_copy(*pattern) : "";
  const std::set<std::string> installonly_nevras = collect_installonly_nevras(base, cancellable);
  if (package_query_cancelled(cancellable)) {
    return {};
  }
  std::map<std::string, PackageRow> rows_by_name_arch;

  for (auto pkg : query) {
    if (package_query_cancelled(cancellable)) {
      rows_by_name_arch.clear();
      return rows_by_name_arch;
    }

    // Use the same case-folded search check as installed rows.
    // Otherwise search casing can change whether an installed row finds its repository candidate.
    if (pattern && !package_matches_search(pkg, pattern_lower, search_options, matching_nevras)) {
      continue;
    }

    // The visible table shows one row per package name and architecture.
    // Repositories can contain more than one EVR, so keep only the newest row before installed rows are merged in.
    // The repo relation is UNKNOWN until compared against the installed set.
    // The merge or annotation helpers resolve it when installed rows are available.
    PackageRow row = make_package_row_with_installonly(pkg, PackageRepoCandidateRelation::UNKNOWN, installonly_nevras);
    row.is_newest_available = true;
    remember_newest_row(rows_by_name_arch, row);
  }

  return rows_by_name_arch;
}

// -----------------------------------------------------------------------------
// Add one available row to an exact-version package view.
// -----------------------------------------------------------------------------
void
add_available_view_row(AvailableViewRows &rows, PackageRow row, const InstalledQueryResult *installed)
{
  if (rows.row_index_by_nevra.count(row.nevra) > 0) {
    return;
  }

  std::string key = row.name_arch_key();
  auto newest_it = rows.newest_available_nevras_by_name_arch.find(key);
  row.is_newest_available =
      newest_it != rows.newest_available_nevras_by_name_arch.end() && newest_it->second == row.nevra;

  const size_t row_index = rows.rows.size();
  if (installed && installed->rows_by_name_arch.contains(key)) {
    auto [visible_it, inserted] = rows.newest_visible_index_by_name_arch.try_emplace(std::move(key), row_index);
    if (!inserted && libdnf5::rpm::evrcmp(row, rows.rows[visible_it->second]) > 0) {
      visible_it->second = row_index;
    }
  }
  rows.rows.push_back(std::move(row));
  rows.row_index_by_nevra.emplace(rows.rows[row_index].nevra, row_index);
}

// -----------------------------------------------------------------------------
// Collect the newest available repo candidate for every package name and architecture tuple.
// This is calculated before search filtering so an older matching version cannot
// become the actionable upgrade target merely because the newest version did not match the search text.
// -----------------------------------------------------------------------------
static std::map<std::string, std::string>
collect_newest_available_nevras_by_name_arch(libdnf5::Base &base, GCancellable *cancellable)
{
  if (package_query_cancelled(cancellable)) {
    return {};
  }

  libdnf5::rpm::PackageQuery query(base);
  query.filter_available();
  query.filter_latest_evr();

  std::map<std::string, std::string> nevras_by_name_arch;
  for (auto pkg : query) {
    if (package_query_cancelled(cancellable)) {
      return {};
    }

    // The query already selects the latest EVR for each name and architecture.
    // Keep the first repository match, as with the full row lookup.
    nevras_by_name_arch.try_emplace(pkg.get_name() + "\n" + pkg.get_arch(), pkg.get_nevra());
  }

  return nevras_by_name_arch;
}

// -----------------------------------------------------------------------------
// Collect one visible row per exact available NEVRA.
// Repository copies of the same NEVRA are hidden, but distinct versions remain visible.
// -----------------------------------------------------------------------------
static AvailableViewRows
collect_available_view_rows(libdnf5::Base &base,
                            GCancellable *cancellable,
                            const DnfBackendSearchOptions &search_options,
                            const std::string *pattern,
                            const std::set<std::string> *matching_nevras,
                            const InstalledQueryResult &installed)
{
  AvailableViewRows result;
  result.newest_available_nevras_by_name_arch = collect_newest_available_nevras_by_name_arch(base, cancellable);
  if (package_query_cancelled(cancellable)) {
    result = AvailableViewRows {};
    return result;
  }

  const std::string pattern_lower = pattern ? utf8_casefold_copy(*pattern) : "";
  const std::set<std::string> installonly_nevras = collect_installonly_nevras(base, cancellable);
  if (package_query_cancelled(cancellable)) {
    result = AvailableViewRows {};
    return result;
  }

  libdnf5::rpm::PackageQuery query(base);
  query.filter_available();
  if (package_query_cancelled(cancellable)) {
    return {};
  }

  // Reserve the upper bound for a full list, including installed rows added during the merge.
  // Filtered searches may match very few packages, so let their result vector grow as needed.
  if (!pattern) {
    result.rows.reserve(query.size() + installed.rows.size());
  }

  for (auto pkg : query) {
    if (package_query_cancelled(cancellable)) {
      result = AvailableViewRows {};
      return result;
    }

    if (pattern && !package_matches_search(pkg, pattern_lower, search_options, matching_nevras)) {
      continue;
    }

    add_available_view_row(
        result,
        make_package_row_with_installonly(pkg, PackageRepoCandidateRelation::UNKNOWN, installonly_nevras),
        &installed);
  }

  return result;
}

// -----------------------------------------------------------------------------
// Collect newest repo candidates only for package names present in the selected rows.
// This keeps annotation and exact-package lookup from scanning unrelated repo packages.
// -----------------------------------------------------------------------------
static std::map<std::string, PackageRow>
collect_newest_available_rows_for_package_names(libdnf5::Base &base,
                                                GCancellable *cancellable,
                                                const std::vector<PackageRow> &package_rows)
{
  std::map<std::string, PackageRow> rows_by_name_arch;
  std::vector<std::string> names = package_names_from_rows(package_rows);
  if (names.empty()) {
    return rows_by_name_arch;
  }
  const std::set<std::string> installonly_nevras = collect_installonly_nevras(base, cancellable);
  if (package_query_cancelled(cancellable)) {
    return {};
  }

  libdnf5::rpm::PackageQuery query(base);
  query.filter_available();
  query.filter_name(names, libdnf5::sack::QueryCmp::EQ);
  query.filter_latest_evr();

  for (auto pkg : query) {
    if (package_query_cancelled(cancellable)) {
      rows_by_name_arch.clear();
      return rows_by_name_arch;
    }

    PackageRow row = make_package_row_with_installonly(pkg, PackageRepoCandidateRelation::UNKNOWN, installonly_nevras);
    row.is_newest_available = true;
    remember_newest_row(rows_by_name_arch, row);
  }

  return rows_by_name_arch;
}

// -----------------------------------------------------------------------------
// Collect exact available package IDs for package names present in the selected rows.
// -----------------------------------------------------------------------------
static std::set<std::string>
collect_repo_nevras_for_package_names(libdnf5::Base &base,
                                      GCancellable *cancellable,
                                      const std::vector<PackageRow> &package_rows)
{
  std::set<std::string> repo_nevras;
  std::vector<std::string> names = package_names_from_rows(package_rows);
  if (names.empty()) {
    return repo_nevras;
  }

  libdnf5::rpm::PackageQuery query(base);
  query.filter_name(names, libdnf5::sack::QueryCmp::EQ);
  // Reinstall needs a repository copy of the installed NEVRA. libdnf's available filter removes installed packages.
  query.filter_repo_id("@System", libdnf5::sack::QueryCmp::NEQ);

  for (auto pkg : query) {
    if (package_query_cancelled(cancellable)) {
      repo_nevras.clear();
      return repo_nevras;
    }

    repo_nevras.insert(pkg.get_nevra());
  }

  return repo_nevras;
}

// -----------------------------------------------------------------------------
// Mark installed rows whose exact NEVRA is still available from repositories.
// -----------------------------------------------------------------------------
static void
annotate_installed_rows_with_exact_available_nevras(std::vector<PackageRow> &installed_rows,
                                                    const std::set<std::string> &available_nevras)
{
  for (auto &row : installed_rows) {
    row.repo_candidate_exact_available = available_nevras.count(row.nevra) > 0;
  }
}

// -----------------------------------------------------------------------------
// Collect installed package rows and the corresponding exact NEVRA and name and architecture caches in one pass.
// When a search term is provided, filter the installed list with the same search semantics used for repo-backed rows.
// -----------------------------------------------------------------------------
InstalledQueryResult
collect_installed_rows(libdnf5::Base &base,
                       GCancellable *cancellable,
                       const DnfBackendSearchOptions &search_options,
                       const std::string *pattern,
                       const std::set<std::string> *matching_nevras)
{
  InstalledQueryResult result;
  const std::string pattern_lower = pattern ? utf8_casefold_copy(*pattern) : "";
  const std::set<std::string> installonly_nevras = collect_installonly_nevras(base, cancellable);
  if (package_query_cancelled(cancellable)) {
    return result;
  }

  libdnf5::rpm::PackageQuery query(base);
  query.filter_installed();

  for (auto pkg : query) {
    if (package_query_cancelled(cancellable)) {
      result.rows.clear();
      result.nevras.clear();
      result.rows_by_name_arch.clear();
      return result;
    }

    if (pattern && !package_matches_search(pkg, pattern_lower, search_options, matching_nevras)) {
      continue;
    }

    PackageRow row = make_package_row_with_installonly(pkg, PackageRepoCandidateRelation::UNKNOWN, installonly_nevras);
    // The exact NEVRA set answers "is this precise package installed".
    // The name and architecture map answers "which installed package matches
    // this available update candidate".
    result.nevras.insert(row.nevra);
    remember_newest_row(result.rows_by_name_arch, row);
    result.rows.push_back(row);
  }

  return result;
}

// -----------------------------------------------------------------------------
// Rebuild the installed name and architecture lookup from the current row data.
// Call this after changing installed rows so the published lookup matches the rows returned to the UI.
// -----------------------------------------------------------------------------
static void
refresh_installed_row_lookup(InstalledQueryResult &installed)
{
  installed.rows_by_name_arch.clear();
  for (const auto &row : installed.rows) {
    remember_newest_row(installed.rows_by_name_arch, row);
  }
}

// -----------------------------------------------------------------------------
// Mark exact reinstall availability and update the installed row lookup.
// -----------------------------------------------------------------------------
static void
annotate_installed_result_with_exact_available_nevras(InstalledQueryResult &installed,
                                                      const std::set<std::string> &available_nevras)
{
  annotate_installed_rows_with_exact_available_nevras(installed.rows, available_nevras);
  refresh_installed_row_lookup(installed);
}

// -----------------------------------------------------------------------------
// Add exact reinstall availability when repo metadata is available.
// Installed queries must keep working from the local rpmdb when this fails.
// -----------------------------------------------------------------------------
static void
annotate_installed_result_with_exact_available_nevras_best_effort(libdnf5::Base &base,
                                                                  InstalledQueryResult &installed,
                                                                  GCancellable *cancellable)
{
  try {
    std::set<std::string> available_nevras = collect_repo_nevras_for_package_names(base, cancellable, installed.rows);
    if (package_query_cancelled(cancellable)) {
      return;
    }

    annotate_installed_result_with_exact_available_nevras(installed, available_nevras);
  } catch (const std::exception &e) {
    DNFUI_TRACE("Installed row exact availability annotation skipped: %s", e.what());
  }
}

// -----------------------------------------------------------------------------
// Compare one installed row against the newest visible repo candidate for the same name and architecture tuple.
// Store the resolved relation on the installed row.
// -----------------------------------------------------------------------------
static void
annotate_installed_row_with_repo_candidate(PackageRow &installed_row, const PackageRow *candidate)
{
  if (!candidate) {
    installed_row.repo_candidate_relation = PackageRepoCandidateRelation::NONE;
    installed_row.repo_candidate.reset();
    return;
  }

  installed_row.set_repo_candidate({
      .nevra = candidate->nevra,
      .epoch = candidate->epoch,
      .version = candidate->version,
      .release = candidate->release,
      .repo = candidate->repo,
      .is_newest_available = candidate->is_newest_available,
  });
  if (candidate->nevra == installed_row.nevra) {
    installed_row.repo_candidate_exact_available = true;
  }
  int cmp = libdnf5::rpm::evrcmp(*candidate, installed_row);
  if (cmp > 0) {
    installed_row.repo_candidate_relation = PackageRepoCandidateRelation::NEWER;
  } else if (cmp < 0) {
    installed_row.repo_candidate_relation = PackageRepoCandidateRelation::OLDER;
  } else {
    installed_row.repo_candidate_relation = PackageRepoCandidateRelation::SAME;
  }
}

void
annotate_installed_row_with_repo_candidate(PackageRow &installed_row,
                                           const std::map<std::string, PackageRow> &available_rows)
{
  auto it = available_rows.find(installed_row.name_arch_key());
  annotate_installed_row_with_repo_candidate(installed_row, it == available_rows.end() ? nullptr : &it->second);
}

static void
annotate_installed_row_with_repo_candidate(PackageRow &installed_row, const AvailableViewRows &available_rows)
{
  auto it = available_rows.newest_visible_index_by_name_arch.find(installed_row.name_arch_key());
  const PackageRow *candidate = nullptr;
  if (it != available_rows.newest_visible_index_by_name_arch.end()) {
    candidate = &available_rows.rows[it->second];
  }
  annotate_installed_row_with_repo_candidate(installed_row, candidate);
}

// -----------------------------------------------------------------------------
// Add repo-candidate state to installed rows when repo metadata is available.
// Installed queries must keep working from the local rpmdb, so failures here leave the repo relation as UNKNOWN.
// -----------------------------------------------------------------------------
void
annotate_installed_rows_with_repo_candidates_best_effort(std::vector<PackageRow> &installed_rows,
                                                         GCancellable *cancellable,
                                                         const AvailableRowsProvider &available_rows_provider)
{
  if (installed_rows.empty()) {
    return;
  }

  try {
    auto available_rows = available_rows_provider(cancellable);
    if (package_query_cancelled(cancellable)) {
      return;
    }

    for (auto &row : installed_rows) {
      annotate_installed_row_with_repo_candidate(row, available_rows);
    }
  } catch (const std::exception &e) {
    DNFUI_TRACE("Installed row repo annotation skipped: %s", e.what());
  }
}

// -----------------------------------------------------------------------------
// Build the merged package view used by search and browse.
// Start with visible repo-backed candidates, then add installed-only rows for missing name and architecture tuples.
// If an installed package is newer than the repo candidate,
// keep the installed row so the UI can show that state directly.
//
// Note on repo_candidate_relation in the returned rows:
// Without repository metadata, installed rows retain UNKNOWN.
// With repository metadata:
//   - Installed rows promoted into the map carry a fully resolved relation.
//     This covers LOCAL_ONLY, OLDER, and installed-newer-than-repo rows.
//   - Available rows that stay in the map without a matching installed entry
//     keep repo_candidate_relation = UNKNOWN because no installed counterpart
//     was found during this pass.
//   - dnf_backend_resolve_installed_package handles UNKNOWN on available rows
//     through its installed-cache EVR comparison fallback.
//
// Code that reads repo_candidate_relation directly should treat UNKNOWN on a non-installed row
// as "no installed counterpart known", not as a failed repo lookup.
// -----------------------------------------------------------------------------
std::vector<PackageRow>
visible_rows_from_maps(std::map<std::string, PackageRow> available_rows,
                       const std::map<std::string, PackageRow> &installed_rows,
                       bool repo_metadata_available)
{
  for (const auto &[key, stored_installed_row] : installed_rows) {
    PackageRow installed_row = stored_installed_row;
    if (repo_metadata_available) {
      annotate_installed_row_with_repo_candidate(installed_row, available_rows);
    }

    auto visible_it = available_rows.find(key);
    if (visible_it == available_rows.end()) {
      available_rows.emplace(key, std::move(installed_row));
      continue;
    }

    if (libdnf5::rpm::evrcmp(installed_row, visible_it->second) > 0) {
      visible_it->second = std::move(installed_row);
    }
  }

  std::vector<PackageRow> rows;
  rows.reserve(available_rows.size());
  for (auto &[key, row] : available_rows) {
    rows.push_back(std::move(row));
  }
  return rows;
}

// -----------------------------------------------------------------------------
// Build an exact-version package view.
// Available rows remain one row per exact NEVRA. Installed NEVRAs that are not already visible are added separately.
// -----------------------------------------------------------------------------
std::vector<PackageRow>
visible_rows_from_available_view(AvailableViewRows available_rows,
                                 const InstalledQueryResult &installed,
                                 bool repo_metadata_available)
{
  for (const auto &stored_installed_row : installed.rows) {
    auto visible_it = available_rows.row_index_by_nevra.find(stored_installed_row.nevra);
    if (visible_it != available_rows.row_index_by_nevra.end()) {
      PackageRow &visible_row = available_rows.rows[visible_it->second];
      if (repo_metadata_available) {
        annotate_installed_row_with_repo_candidate(visible_row, available_rows);
      }
      visible_row.repo_candidate_exact_available = true;
      continue;
    }

    PackageRow installed_row = stored_installed_row;
    if (repo_metadata_available) {
      annotate_installed_row_with_repo_candidate(installed_row, available_rows);
    }
    const size_t row_index = available_rows.rows.size();
    available_rows.rows.push_back(std::move(installed_row));
    available_rows.row_index_by_nevra.emplace(available_rows.rows[row_index].nevra, row_index);
  }

  return std::move(available_rows.rows);
}

} // namespace dnf_backend_internal

using namespace dnf_backend_internal;

// -----------------------------------------------------------------------------
// Search merged repo and installed-only package rows and stop early when the task cancellable is set.
// -----------------------------------------------------------------------------
std::vector<PackageRow>
dnf_backend_search_package_rows_interruptible(const std::string &pattern,
                                              const DnfBackendSearchOptions &search_options,
                                              GCancellable *cancellable,
                                              BaseRepoState *repo_state_out)
{
  std::vector<PackageRow> rows;
  InstalledQueryResult installed_snapshot;
  std::set<std::string> protected_names;
  BaseRepoState repo_state = BaseRepoState::LIVE_METADATA;
  {
    try {
      std::optional<TemporaryBaseRead> filelists_read;
      std::optional<BaseRead> normal_read;
      if (search_options.mode == DnfBackendSearchMode::FILES) {
        filelists_read.emplace(BaseManager::instance().acquire_filelists_read(cancellable));
      } else {
        normal_read.emplace(BaseManager::instance().acquire_read(cancellable));
      }
      libdnf5::Base &base = filelists_read ? *filelists_read->base : normal_read->base;
      repo_state = filelists_read ? filelists_read->repo_state : normal_read->repo_state;
      const bool repo_metadata_available = repo_state != BaseRepoState::INSTALLED_ONLY;
      // The shared installed snapshot must contain every installed package, not
      // only the rows that matched this search.
      // The UI uses it later for package status, action buttons, and pending action handling.
      const DnfBackendSearchOptions snapshot_search_options {};
      installed_snapshot = collect_installed_rows(base, cancellable, snapshot_search_options);
      if (package_query_cancelled(cancellable)) {
        return {};
      }

      std::set<std::string> available_nevras =
          collect_repo_nevras_for_package_names(base, cancellable, installed_snapshot.rows);
      if (package_query_cancelled(cancellable)) {
        return {};
      }
      annotate_installed_result_with_exact_available_nevras(installed_snapshot, available_nevras);

      protected_names = collect_self_protected_package_names(base);
      std::set<std::string> found_nevras;
      if (search_options.mode != DnfBackendSearchMode::PACKAGES) {
        found_nevras = collect_matching_nevras(base, pattern, cancellable, search_options.mode);
      }
      if (package_query_cancelled(cancellable)) {
        return {};
      }
      const std::set<std::string> *matching_nevras =
          search_options.mode != DnfBackendSearchMode::PACKAGES ? &found_nevras : nullptr;
      if (search_options.latest_only) {
        auto available_rows =
            collect_available_rows_by_name_arch(base, cancellable, search_options, &pattern, matching_nevras);
        if (package_query_cancelled(cancellable)) {
          return {};
        }

        // This scan is only for installed rows that match the search term.
        // Those rows can still appear in the visible search result when no repo candidate
        // is shown for the same package name and architecture.
        InstalledQueryResult filtered_installed =
            collect_installed_rows(base, cancellable, search_options, &pattern, matching_nevras);
        if (package_query_cancelled(cancellable)) {
          return {};
        }
        annotate_installed_result_with_exact_available_nevras(filtered_installed, available_nevras);

        rows = visible_rows_from_maps(
            std::move(available_rows), filtered_installed.rows_by_name_arch, repo_metadata_available);
      } else {
        AvailableViewRows available_rows = collect_available_view_rows(
            base, cancellable, search_options, &pattern, matching_nevras, installed_snapshot);
        if (package_query_cancelled(cancellable)) {
          return {};
        }

        InstalledQueryResult filtered_installed =
            collect_installed_rows(base, cancellable, search_options, &pattern, matching_nevras);
        if (package_query_cancelled(cancellable)) {
          return {};
        }
        annotate_installed_result_with_exact_available_nevras(filtered_installed, available_nevras);

        rows = visible_rows_from_available_view(std::move(available_rows), filtered_installed, repo_metadata_available);
      }
    } catch (const BaseOperationCancelled &) {
      return {};
    }
  }

  publish_installed_snapshot(std::move(installed_snapshot), std::move(protected_names));
  if (repo_state_out) {
    *repo_state_out = repo_state;
  }
  return rows;
}

// -----------------------------------------------------------------------------
// Query installed packages via libdnf5 and return structured rows in one pass.
// The exact-NEVRA cache is updated only after a complete uncancelled scan.
// A cancelled worker cannot publish a partial installed snapshot.
//
// Thread-safety:
//   The Base read lock and g_installed_mutex must never be held at the same time.
//   Rows are collected while the Base lock is held, then the lock is
//   released before publish_installed_snapshot acquires g_installed_mutex.
// -----------------------------------------------------------------------------
static std::vector<PackageRow>
get_installed_package_rows_interruptible(GCancellable *cancellable, bool unneeded_only)
{
  InstalledQueryResult installed;
  std::set<std::string> protected_names;
  std::vector<PackageRow> unneeded_rows;
  {
    try {
      auto read = BaseManager::instance().acquire_read(cancellable);
      libdnf5::Base &base = read.base;
      const DnfBackendSearchOptions search_options {};
      installed = collect_installed_rows(base, cancellable, search_options);
      if (package_query_cancelled(cancellable)) {
        return {};
      }

      annotate_installed_result_with_exact_available_nevras_best_effort(base, installed, cancellable);

      // Installed listing is allowed to work from the local rpmdb alone.
      // Repo annotation adds upgrade and local-only status when repo metadata
      // is available, but it must not make the installed list fail.
      if (read.repo_state != BaseRepoState::INSTALLED_ONLY) {
        annotate_installed_rows_with_repo_candidates_best_effort(
            installed.rows, cancellable, [&base, &installed](GCancellable *annotation_cancellable) {
              return collect_newest_available_rows_for_package_names(base, annotation_cancellable, installed.rows);
            });
      }
      if (package_query_cancelled(cancellable)) {
        return {};
      }

      refresh_installed_row_lookup(installed);
      protected_names = collect_self_protected_package_names(base);

      if (unneeded_only) {
        libdnf5::rpm::PackageQuery unneeded(base);
        unneeded.filter_installed();
        unneeded.filter_unneeded();
        if (package_query_cancelled(cancellable)) {
          return {};
        }

        std::set<std::string> unneeded_nevras;
        for (const auto &pkg : unneeded) {
          if (package_query_cancelled(cancellable)) {
            return {};
          }
          unneeded_nevras.insert(pkg.get_nevra());
        }

        for (const auto &row : installed.rows) {
          if (package_query_cancelled(cancellable)) {
            return {};
          }
          if (unneeded_nevras.count(row.nevra) > 0) {
            unneeded_rows.push_back(row);
          }
        }
      }
    } catch (const BaseOperationCancelled &) {
      return {};
    }
  }

  if (package_query_cancelled(cancellable)) {
    return {};
  }

  std::vector<PackageRow> visible_rows = unneeded_only ? std::move(unneeded_rows) : std::move(installed.rows);
  // Publish the complete installed snapshot even when only unneeded rows are displayed.
  publish_installed_snapshot(std::move(installed), std::move(protected_names));
  return visible_rows;
}

// -----------------------------------------------------------------------------
// List all installed packages.
// -----------------------------------------------------------------------------
std::vector<PackageRow>
dnf_backend_get_installed_package_rows_interruptible(GCancellable *cancellable)
{
  return get_installed_package_rows_interruptible(cancellable, false);
}

// -----------------------------------------------------------------------------
// List installed packages that libdnf5 considers unneeded.
// -----------------------------------------------------------------------------
std::vector<PackageRow>
dnf_backend_get_unneeded_package_rows_interruptible(GCancellable *cancellable)
{
  return get_installed_package_rows_interruptible(cancellable, true);
}

// -----------------------------------------------------------------------------
// Query the combined browse view via libdnf5.
// The returned rows include the newest available candidate for each package stream.
// Installed RPMs missing from enabled repositories are included as local-only rows.
// -----------------------------------------------------------------------------
std::vector<PackageRow>
dnf_backend_get_browse_package_rows_interruptible(const DnfBackendSearchOptions &search_options,
                                                  GCancellable *cancellable)
{
  std::vector<PackageRow> rows;
  InstalledQueryResult installed;
  std::set<std::string> protected_names;
  {
    try {
      auto read = BaseManager::instance().acquire_read(cancellable);
      libdnf5::Base &base = read.base;
      const bool repo_metadata_available = read.repo_state != BaseRepoState::INSTALLED_ONLY;

      // Browse uses the full installed set because installed-only packages must
      // still be visible even when no enabled repo contains them.
      installed = collect_installed_rows(base, cancellable, search_options);
      if (package_query_cancelled(cancellable)) {
        return {};
      }

      std::set<std::string> available_nevras = collect_repo_nevras_for_package_names(base, cancellable, installed.rows);
      if (package_query_cancelled(cancellable)) {
        return {};
      }
      annotate_installed_result_with_exact_available_nevras(installed, available_nevras);

      protected_names = collect_self_protected_package_names(base);
      if (search_options.latest_only) {
        auto available_rows = collect_available_rows_by_name_arch(base, cancellable, search_options);
        if (package_query_cancelled(cancellable)) {
          return {};
        }
        rows = visible_rows_from_maps(std::move(available_rows), installed.rows_by_name_arch, repo_metadata_available);
      } else {
        AvailableViewRows available_rows =
            collect_available_view_rows(base, cancellable, search_options, nullptr, nullptr, installed);
        if (package_query_cancelled(cancellable)) {
          return {};
        }
        rows = visible_rows_from_available_view(std::move(available_rows), installed, repo_metadata_available);
      }
    } catch (const BaseOperationCancelled &) {
      return {};
    }
  }

  publish_installed_snapshot(std::move(installed), std::move(protected_names));
  return rows;
}

// -----------------------------------------------------------------------------
// Preserve requested identities even when the repository metadata has disappeared.
// -----------------------------------------------------------------------------
std::vector<PackageRow>
dnf_backend_get_package_rows_by_nevras_interruptible(const std::vector<std::string> &nevras,
                                                     GCancellable *cancellable,
                                                     bool &metadata_missing)
{
  metadata_missing = false;
  std::map<std::string, PackageRow> rows_by_nevra;
  if (nevras.empty() || package_query_cancelled(cancellable)) {
    return {};
  }

  for (const auto &nevra : nevras) {
    if (package_query_cancelled(cancellable)) {
      return {};
    }
    PackageRow row;
    row.nevra = nevra;
    row.name = nevra;
    try {
      auto parsed = libdnf5::rpm::Nevra::parse(nevra, { libdnf5::rpm::Nevra::Form::NEVRA });
      if (!parsed.empty()) {
        const auto &identity = parsed.front();
        row.name = identity.get_name();
        row.epoch = identity.get_epoch();
        row.version = identity.get_version();
        row.release = identity.get_release();
        row.arch = identity.get_arch();
      }
    } catch (const std::exception &) {
      // Keep the original identity visible if parsing fails.
    }
    rows_by_nevra.emplace(nevra, std::move(row));
  }

  std::set<std::string> loaded_nevras;
  try {
    auto read = BaseManager::instance().acquire_read(cancellable);
    const auto installonly_nevras = collect_installonly_nevras(read.base, cancellable);
    if (package_query_cancelled(cancellable)) {
      return {};
    }
    libdnf5::rpm::PackageQuery query(read.base);
    query.filter_nevra(nevras);
    for (auto pkg : query) {
      if (package_query_cancelled(cancellable)) {
        return {};
      }
      const std::string nevra = pkg.get_nevra();
      auto row = rows_by_nevra.find(nevra);
      if (row == rows_by_nevra.end()) {
        continue;
      }

      // Prefer an installed copy when the exact package also exists in a repository.
      if (loaded_nevras.count(nevra) == 0 || (pkg.is_installed() && row->second.repo != "@System")) {
        row->second = make_package_row_with_installonly(pkg, PackageRepoCandidateRelation::UNKNOWN, installonly_nevras);
        loaded_nevras.insert(nevra);
      }
    }
  } catch (const BaseOperationCancelled &) {
    return {};
  } catch (const std::exception &) {
    // Metadata is optional when displaying existing package identities.
  }

  if (package_query_cancelled(cancellable)) {
    return {};
  }

  metadata_missing = loaded_nevras.size() != rows_by_nevra.size();
  std::vector<PackageRow> rows;
  rows.reserve(rows_by_nevra.size());
  for (auto &[nevra, row] : rows_by_nevra) {
    rows.push_back(std::move(row));
  }
  return rows;
}

// -----------------------------------------------------------------------------
// Return available package metadata for exact daemon-selected NEVRAs.
// The caller has already decided which packages are upgrade targets.
// This helper only adds metadata for those exact package IDs.
// -----------------------------------------------------------------------------
std::vector<PackageRow>
dnf_backend_get_available_package_metadata_by_nevras_interruptible(const std::vector<std::string> &nevras,
                                                                   GCancellable *cancellable)
{
  std::vector<PackageRow> rows;
  std::set<std::string> requested_nevras(nevras.begin(), nevras.end());
  std::set<std::string> returned_nevras;

  if (requested_nevras.empty()) {
    return rows;
  }

  try {
    auto read = BaseManager::instance().acquire_read(cancellable);
    libdnf5::Base &base = read.base;
    const std::set<std::string> installonly_nevras = collect_installonly_nevras(base, cancellable);
    if (package_query_cancelled(cancellable)) {
      return {};
    }

    libdnf5::rpm::PackageQuery query(base);
    query.filter_available();
    query.filter_nevra(nevras);

    for (auto pkg : query) {
      if (package_query_cancelled(cancellable)) {
        return {};
      }

      std::string nevra = pkg.get_nevra();
      if (requested_nevras.count(nevra) == 0 || returned_nevras.count(nevra) > 0) {
        continue;
      }

      rows.push_back(make_package_row_with_installonly(pkg, PackageRepoCandidateRelation::UNKNOWN, installonly_nevras));
      returned_nevras.insert(std::move(nevra));
    }
  } catch (const BaseOperationCancelled &) {
    return {};
  }

  return rows;
}

// -----------------------------------------------------------------------------
// Check repository copies of installed packages named by daemon upgrade targets.
// Preserve the installed snapshot so a later local refresh can detect package changes.
// -----------------------------------------------------------------------------
void
dnf_backend_refresh_reinstall_availability_interruptible(const std::vector<std::string> &package_names,
                                                         GCancellable *cancellable)
{
  std::set<std::string> names(package_names.begin(), package_names.end());
  names.erase("");
  if (names.empty()) {
    return;
  }

  std::set<std::string> available_nevras;
  try {
    auto read = BaseManager::instance().acquire_read(cancellable);
    if (package_query_cancelled(cancellable)) {
      return;
    }

    if (read.repo_state != BaseRepoState::INSTALLED_ONLY) {
      libdnf5::rpm::PackageQuery query(read.base);
      query.filter_name(std::vector<std::string>(names.begin(), names.end()), libdnf5::sack::QueryCmp::EQ);
      query.filter_repo_id("@System", libdnf5::sack::QueryCmp::NEQ);
      for (auto pkg : query) {
        if (package_query_cancelled(cancellable)) {
          return;
        }
        available_nevras.insert(pkg.get_nevra());
      }
    }
  } catch (const BaseOperationCancelled &) {
    return;
  } catch (const std::exception &) {
    // Repository failures cannot establish that an exact reinstall package is available.
    available_nevras.clear();
  }

  if (!package_query_cancelled(cancellable)) {
    update_installed_reinstall_availability(names, available_nevras);
  }
}

// -----------------------------------------------------------------------------
// Return installed package rows that exactly match one NEVRA.
// Repo relation is added when repository data is available, so pending-action navigation
// can still show local-only or newer-than-repo status when possible.
// -----------------------------------------------------------------------------
std::vector<PackageRow>
dnf_backend_get_installed_package_rows_by_nevra(const std::string &pkg_nevra)
{
  std::vector<PackageRow> packages;

  auto read = BaseManager::instance().acquire_read();
  libdnf5::Base &base = read.base;
  const std::set<std::string> installonly_nevras = collect_installonly_nevras(base, nullptr);
  libdnf5::rpm::PackageQuery query(base);
  query.filter_nevra(pkg_nevra);
  query.filter_installed();

  for (auto pkg : query) {
    packages.push_back(
        make_package_row_with_installonly(pkg, PackageRepoCandidateRelation::UNKNOWN, installonly_nevras));
  }

  if (read.repo_state != BaseRepoState::INSTALLED_ONLY) {
    annotate_installed_rows_with_repo_candidates_best_effort(
        packages, nullptr, [&base, &packages](GCancellable *annotation_cancellable) {
          return collect_newest_available_rows_for_package_names(base, annotation_cancellable, packages);
        });
  }
  InstalledQueryResult installed;
  installed.rows = packages;
  annotate_installed_result_with_exact_available_nevras_best_effort(base, installed, nullptr);
  packages = std::move(installed.rows);

  return packages;
}

// -----------------------------------------------------------------------------
// Return available package rows that exactly match one NEVRA.
// This helper stays repo-only and is used for install-side pending-action navigation and details loading.
// -----------------------------------------------------------------------------
std::vector<PackageRow>
dnf_backend_get_available_package_rows_by_nevra(const std::string &pkg_nevra)
{
  AvailableViewRows visible_rows;

  auto read = BaseManager::instance().acquire_read();
  libdnf5::Base &base = read.base;
  const std::set<std::string> installonly_nevras = collect_installonly_nevras(base, nullptr);
  {
    libdnf5::rpm::PackageQuery query(base);
    query.filter_nevra(pkg_nevra);
    query.filter_available();

    for (auto pkg : query) {
      add_available_view_row(
          visible_rows,
          make_package_row_with_installonly(pkg, PackageRepoCandidateRelation::UNKNOWN, installonly_nevras));
    }
  }

  const auto newest_available_rows = collect_newest_available_rows_for_package_names(base, nullptr, visible_rows.rows);
  for (auto &row : visible_rows.rows) {
    auto newest_it = newest_available_rows.find(row.name_arch_key());
    row.is_newest_available = newest_it != newest_available_rows.end() && newest_it->second.nevra == row.nevra;
  }

  return visible_rows.rows;
}

// -----------------------------------------------------------------------------
// EOF
// -----------------------------------------------------------------------------
