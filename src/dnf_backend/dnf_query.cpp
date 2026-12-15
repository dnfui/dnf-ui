// SPDX-License-Identifier: MIT
// Package row query and merge helpers
//
// Owns browse, search, installed-list, and exact-NEVRA row lookups. The query
// layer reads libdnf5 package data under a caller-local Base read lock and only
// publishes installed-package cache state after a complete uncancelled scan.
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

// Copy retained installed rows and move available rows that are no longer needed.
template <typename Row>
static void
remember_newest_row(std::map<std::string, PackageRow> &rows_by_name_arch, Row &&row)
{
  // try_emplace leaves the row untouched when the key already exists.
  auto [it, inserted] = rows_by_name_arch.try_emplace(row.name_arch_key(), std::forward<Row>(row));
  if (!inserted && libdnf5::rpm::evrcmp(row, it->second) > 0) {
    it->second = std::forward<Row>(row);
  }
}

// Restrict candidate queries to the names present in the selected rows.
static std::vector<std::string>
package_names_from_rows(const std::vector<PackageRow> &package_rows)
{
  std::set<std::string> names;
  for (const auto &row : package_rows) {
    names.insert(row.name);
  }

  return { names.begin(), names.end() };
}

// Use Unicode case folding to match GTK's case-insensitive search, including non-ASCII summaries.
static std::string
utf8_casefold_copy(const std::string &text)
{
  char *folded = g_utf8_casefold(text.c_str(), -1);
  std::string result = folded ? folded : "";
  g_free(folded);
  return result;
}

// Only an asterisk or question mark enables wildcard matching in normal package search.
static bool
search_pattern_uses_wildcards(const std::string &pattern)
{
  return pattern.find('*') != std::string::npos || pattern.find('?') != std::string::npos;
}

static bool
search_text_matches_pattern(const std::string &text_lower, const std::string &pattern_lower, bool use_wildcards)
{
  if (use_wildcards) {
    return fnmatch(pattern_lower.c_str(), text_lower.c_str(), 0) == 0;
  }

  return text_lower.find(pattern_lower) != std::string::npos;
}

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
  // Exact package searches match the name literally, without wildcards or description matching.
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

  // Include summaries in description searches because they are the descriptive text shown in the table.
  std::string summary = utf8_casefold_copy(pkg.get_summary());
  if (search_text_matches_pattern(summary, pattern_lower, use_wildcards)) {
    return true;
  }

  std::string description = utf8_casefold_copy(pkg.get_description());
  return search_text_matches_pattern(description, pattern_lower, use_wildcards);
}

std::set<std::string>
collect_matching_nevras(libdnf5::Base &base,
                        const std::string &pattern,
                        GCancellable *cancellable,
                        DnfBackendSearchMode mode)
{
  // IMPORTANT: File searches must report incomplete metadata rather than missing matches.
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

      // A repository with no packages cannot contribute file matches even if it lacks file lists.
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

std::set<std::string>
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

static PackageRow
make_package_row_with_installonly(const libdnf5::rpm::Package &pkg,
                                  PackageRepoCandidateRelation repo_candidate_relation,
                                  const std::set<std::string> &installonly_nevras)
{
  PackageRow row = make_package_row(pkg, repo_candidate_relation);
  row.installonly = installonly_nevras.count(row.nevra) > 0;
  return row;
}

// Select the latest versions before applying search filters, keeping one row per name and architecture.
std::map<std::string, PackageRow>
collect_available_rows_by_name_arch(libdnf5::Base &base,
                                    GCancellable *cancellable,
                                    const std::set<std::string> &installonly_nevras,
                                    const DnfBackendSearchOptions &search_options,
                                    const std::string *pattern,
                                    const std::set<std::string> *matching_nevras)
{
  libdnf5::rpm::PackageQuery query(base);
  query.filter_available();
  query.filter_latest_evr();

  const std::string pattern_lower = pattern ? utf8_casefold_copy(*pattern) : "";
  if (package_query_cancelled(cancellable)) {
    return {};
  }
  std::map<std::string, PackageRow> rows_by_name_arch;

  for (auto pkg : query) {
    if (package_query_cancelled(cancellable)) {
      rows_by_name_arch.clear();
      return rows_by_name_arch;
    }

    // Use the same search rules as installed rows so casing does not affect candidate matching.
    if (pattern && !package_matches_search(pkg, pattern_lower, search_options, matching_nevras)) {
      continue;
    }

    // Leave the relation unknown until the candidate can be compared with installed packages.
    PackageRow row = make_package_row_with_installonly(pkg, PackageRepoCandidateRelation::UNKNOWN, installonly_nevras);
    row.is_newest_available = true;
    remember_newest_row(rows_by_name_arch, std::move(row));
  }

  return rows_by_name_arch;
}

void
add_available_view_row(AvailableViewRows &rows, PackageRow row, const InstalledQueryResult *installed)
{
  // Hide duplicate repository copies without hiding distinct package versions.
  if (rows.row_index_by_nevra.count(row.nevra) > 0) {
    return;
  }

  std::string key = row.name_arch_key();
  auto newest_it = rows.newest_available_nevras_by_name_arch.find(key);
  row.is_newest_available =
      newest_it != rows.newest_available_nevras_by_name_arch.end() && newest_it->second == row.nevra;

  const size_t row_index = rows.rows.size();
  // Track the newest visible candidate only for names and architectures present in the installed lookup.
  if (installed && installed->rows_by_name_arch.contains(key)) {
    auto [visible_it, inserted] = rows.newest_visible_index_by_name_arch.try_emplace(std::move(key), row_index);
    if (!inserted && libdnf5::rpm::evrcmp(row, rows.rows[visible_it->second]) > 0) {
      visible_it->second = row_index;
    }
  }
  rows.rows.push_back(std::move(row));
  rows.row_index_by_nevra.emplace(rows.rows[row_index].nevra, row_index);
}

// IMPORTANT: Determine the newest available version before filtering so an older match cannot become the upgrade
// target.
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

    // Keep the first repository copy of the latest version, as in the full row lookup.
    nevras_by_name_arch.try_emplace(pkg.get_name() + "\n" + pkg.get_arch(), pkg.get_nevra());
  }

  return nevras_by_name_arch;
}

// Keep distinct versions in this view rather than only the latest version of each name and architecture.
static AvailableViewRows
collect_available_view_rows(libdnf5::Base &base,
                            GCancellable *cancellable,
                            const std::set<std::string> &installonly_nevras,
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
  if (package_query_cancelled(cancellable)) {
    result = AvailableViewRows {};
    return result;
  }

  libdnf5::rpm::PackageQuery query(base);
  query.filter_available();
  if (package_query_cancelled(cancellable)) {
    return {};
  }

  // Reserve space for the full list and later installed rows only when the query is unfiltered.
  // Search results can be much smaller than the repository package count.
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

// Limit candidate annotation and exact-package lookups to the relevant names to avoid scanning unrelated packages.
static std::map<std::string, PackageRow>
collect_newest_available_rows_for_package_names(libdnf5::Base &base,
                                                GCancellable *cancellable,
                                                const std::set<std::string> &installonly_nevras,
                                                const std::vector<PackageRow> &package_rows)
{
  std::map<std::string, PackageRow> rows_by_name_arch;
  std::vector<std::string> names = package_names_from_rows(package_rows);
  if (names.empty()) {
    return rows_by_name_arch;
  }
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
    remember_newest_row(rows_by_name_arch, std::move(row));
  }

  return rows_by_name_arch;
}

std::set<std::string>
collect_available_installed_nevras(libdnf5::Base &base,
                                   GCancellable *cancellable,
                                   const InstalledQueryResult &installed)
{
  std::set<std::string> repo_nevras;
  std::vector<std::string> names = package_names_from_rows(installed.rows);
  if (names.empty()) {
    return repo_nevras;
  }

  libdnf5::rpm::PackageQuery query(base);
  query.filter_name(names, libdnf5::sack::QueryCmp::EQ);
  // NOTE: Reinstall needs a repository copy of the installed NEVRA. libdnf's available filter removes installed
  // packages.
  query.filter_repo_id("@System", libdnf5::sack::QueryCmp::NEQ);

  for (auto pkg : query) {
    if (package_query_cancelled(cancellable)) {
      repo_nevras.clear();
      return repo_nevras;
    }

    std::string nevra = pkg.get_nevra();
    if (installed.nevras.contains(nevra)) {
      repo_nevras.insert(std::move(nevra));
    }
  }

  return repo_nevras;
}

static void
add_installed_row(InstalledQueryResult &result, PackageRow row)
{
  // Keep every installed NEVRA, but only the newest installed row per name and architecture for comparisons.
  result.nevras.insert(row.nevra);
  remember_newest_row(result.rows_by_name_arch, row);
  result.rows.push_back(std::move(row));
}

InstalledQueryResult
collect_installed_rows(libdnf5::Base &base,
                       GCancellable *cancellable,
                       const std::set<std::string> &installonly_nevras,
                       const DnfBackendSearchOptions &search_options,
                       const std::string *pattern,
                       const std::set<std::string> *matching_nevras,
                       InstalledQueryResult *full_snapshot)
{
  InstalledQueryResult result;
  if (full_snapshot) {
    *full_snapshot = {};
  }
  const std::string pattern_lower = pattern ? utf8_casefold_copy(*pattern) : "";
  if (package_query_cancelled(cancellable)) {
    return result;
  }

  libdnf5::rpm::PackageQuery query(base);
  query.filter_installed();

  for (auto pkg : query) {
    if (package_query_cancelled(cancellable)) {
      if (full_snapshot) {
        *full_snapshot = {};
      }
      return {};
    }

    const bool matches = !pattern || package_matches_search(pkg, pattern_lower, search_options, matching_nevras);
    if (!matches && !full_snapshot) {
      continue;
    }

    PackageRow row = make_package_row_with_installonly(pkg, PackageRepoCandidateRelation::UNKNOWN, installonly_nevras);
    if (full_snapshot) {
      if (matches) {
        add_installed_row(result, row);
      }
      add_installed_row(*full_snapshot, std::move(row));
    } else {
      add_installed_row(result, std::move(row));
    }
  }

  return result;
}

void
annotate_installed_result_with_exact_available_nevras(InstalledQueryResult &installed,
                                                      const std::set<std::string> &available_nevras)
{
  for (auto &row : installed.rows) {
    row.repo_candidate_exact_available = available_nevras.count(row.nevra) > 0;
  }

  for (auto &[key, row] : installed.rows_by_name_arch) {
    row.repo_candidate_exact_available = available_nevras.count(row.nevra) > 0;
  }
}

// Repository lookup failures must not prevent listing installed packages from the local rpmdb.
static void
annotate_installed_result_with_exact_available_nevras_best_effort(libdnf5::Base &base,
                                                                  InstalledQueryResult &installed,
                                                                  GCancellable *cancellable)
{
  try {
    std::set<std::string> available_nevras = collect_available_installed_nevras(base, cancellable, installed);
    if (package_query_cancelled(cancellable)) {
      return;
    }

    annotate_installed_result_with_exact_available_nevras(installed, available_nevras);
  } catch (const std::exception &e) {
    DNFUI_TRACE("Installed row exact availability annotation skipped: %s", e.what());
  }
}

static void
annotate_installed_row_with_repo_candidate(PackageRow &installed_row, const PackageRow *candidate)
{
  // NOTE: NONE means a successful candidate lookup found no match, unlike UNKNOWN when no lookup was completed.
  if (!candidate) {
    installed_row.repo_candidate_relation = PackageRepoCandidateRelation::NONE;
    installed_row.repo_candidate.reset();
    return;
  }

  int cmp = libdnf5::rpm::evrcmp(*candidate, installed_row);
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

// Keep installed rows usable without repository metadata. A failed lookup leaves their relation unknown.
void
annotate_installed_result_with_repo_candidates_best_effort(InstalledQueryResult &installed,
                                                           GCancellable *cancellable,
                                                           const AvailableRowsProvider &available_rows_provider)
{
  if (installed.rows.empty()) {
    return;
  }

  try {
    auto available_rows = available_rows_provider(cancellable);
    if (package_query_cancelled(cancellable)) {
      return;
    }

    for (auto &row : installed.rows) {
      const std::string key = row.name_arch_key();
      auto candidate = available_rows.find(key);
      auto newest = installed.rows_by_name_arch.find(key);
      annotate_installed_row_with_repo_candidate(row, candidate == available_rows.end() ? nullptr : &candidate->second);

      // Keep candidate metadata in the lookup consistent with the newest installed row.
      if (newest != installed.rows_by_name_arch.end() && newest->second.nevra == row.nevra) {
        newest->second.repo_candidate_relation = row.repo_candidate_relation;
        newest->second.repo_candidate = row.repo_candidate;
        newest->second.repo_candidate_exact_available = row.repo_candidate_exact_available;
      }
    }
  } catch (const std::exception &e) {
    DNFUI_TRACE("Installed row repo annotation skipped: %s", e.what());
  }
}

// With repository metadata, installed rows added to the map have a resolved candidate relation.
// Without metadata, their relation remains UNKNOWN.
// An available row with UNKNOWN has no resolved installed counterpart in this view, not necessarily a failed lookup.
// dnf_backend_resolve_installed_package uses the installed snapshot for version comparisons on non-installed rows.
std::vector<PackageRow>
visible_rows_from_maps(std::map<std::string, PackageRow> available_rows,
                       const std::map<std::string, PackageRow> &installed_rows,
                       bool repo_metadata_available)
{
  for (const auto &[key, stored_installed_row] : installed_rows) {
    auto visible_it = available_rows.find(key);
    // Keep a newer installed version visible even when the repository contains an older candidate.
    if (visible_it != available_rows.end() && libdnf5::rpm::evrcmp(stored_installed_row, visible_it->second) <= 0) {
      continue;
    }

    PackageRow installed_row = stored_installed_row;
    if (repo_metadata_available) {
      annotate_installed_row_with_repo_candidate(installed_row,
                                                 visible_it == available_rows.end() ? nullptr : &visible_it->second);
    }

    if (visible_it == available_rows.end()) {
      available_rows.emplace(key, std::move(installed_row));
    } else {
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

// Keep repository rows for exact installed matches and append installed versions missing from the view.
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
      // File searches need file lists that ordinary package queries do not load.
      if (search_options.mode == DnfBackendSearchMode::FILES) {
        filelists_read.emplace(BaseManager::instance().acquire_filelists_read(cancellable));
      } else {
        normal_read.emplace(BaseManager::instance().acquire_read(cancellable));
      }
      libdnf5::Base &base = filelists_read ? *filelists_read->base : normal_read->base;
      repo_state = filelists_read ? filelists_read->repo_state : normal_read->repo_state;
      const bool repo_metadata_available = repo_state != BaseRepoState::INSTALLED_ONLY;
      std::set<std::string> found_nevras;
      if (search_options.mode != DnfBackendSearchMode::PACKAGES) {
        found_nevras = collect_matching_nevras(base, pattern, cancellable, search_options.mode);
      }
      if (package_query_cancelled(cancellable)) {
        return {};
      }
      const std::set<std::string> *matching_nevras =
          search_options.mode != DnfBackendSearchMode::PACKAGES ? &found_nevras : nullptr;

      const auto installonly_nevras = collect_installonly_nevras(base, cancellable);
      if (package_query_cancelled(cancellable)) {
        return {};
      }

      // Package status, action buttons and pending actions need the full installed snapshot, not search matches.
      // Include matching installed packages even when no repository candidate matches the search.
      InstalledQueryResult filtered_installed = collect_installed_rows(
          base, cancellable, installonly_nevras, search_options, &pattern, matching_nevras, &installed_snapshot);
      if (package_query_cancelled(cancellable)) {
        return {};
      }

      std::set<std::string> available_nevras =
          collect_available_installed_nevras(base, cancellable, installed_snapshot);
      if (package_query_cancelled(cancellable)) {
        return {};
      }
      annotate_installed_result_with_exact_available_nevras(installed_snapshot, available_nevras);
      annotate_installed_result_with_exact_available_nevras(filtered_installed, available_nevras);

      protected_names = collect_self_protected_package_names(base);
      if (search_options.latest_only) {
        auto available_rows = collect_available_rows_by_name_arch(
            base, cancellable, installonly_nevras, search_options, &pattern, matching_nevras);
        if (package_query_cancelled(cancellable)) {
          return {};
        }

        rows = visible_rows_from_maps(
            std::move(available_rows), filtered_installed.rows_by_name_arch, repo_metadata_available);
      } else {
        AvailableViewRows available_rows = collect_available_view_rows(
            base, cancellable, installonly_nevras, search_options, &pattern, matching_nevras, installed_snapshot);
        if (package_query_cancelled(cancellable)) {
          return {};
        }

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

// IMPORTANT: Publish only complete, uncancelled installed scans.
// Release the Base read lock before publishing, which acquires g_installed_mutex.
// Never hold both locks at the same time.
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
      const auto installonly_nevras = collect_installonly_nevras(base, cancellable);
      if (package_query_cancelled(cancellable)) {
        return {};
      }
      const DnfBackendSearchOptions search_options {};
      installed = collect_installed_rows(base, cancellable, installonly_nevras, search_options);
      if (package_query_cancelled(cancellable)) {
        return {};
      }

      annotate_installed_result_with_exact_available_nevras_best_effort(base, installed, cancellable);

      // Repository annotation is optional so installed packages remain visible when metadata is unavailable.
      if (read.repo_state != BaseRepoState::INSTALLED_ONLY) {
        annotate_installed_result_with_repo_candidates_best_effort(
            installed, cancellable, [&base, &installed, &installonly_nevras](GCancellable *annotation_cancellable) {
              return collect_newest_available_rows_for_package_names(
                  base, annotation_cancellable, installonly_nevras, installed.rows);
            });
      }
      if (package_query_cancelled(cancellable)) {
        return {};
      }

      protected_names = collect_self_protected_package_names(base);

      // Use libdnf5's unneeded classification without altering the full installed snapshot.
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

std::vector<PackageRow>
dnf_backend_get_installed_package_rows_interruptible(GCancellable *cancellable)
{
  return get_installed_package_rows_interruptible(cancellable, false);
}

std::vector<PackageRow>
dnf_backend_get_unneeded_package_rows_interruptible(GCancellable *cancellable)
{
  return get_installed_package_rows_interruptible(cancellable, true);
}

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

      const auto installonly_nevras = collect_installonly_nevras(base, cancellable);
      if (package_query_cancelled(cancellable)) {
        return {};
      }

      // Include installed packages even when no enabled repository contains them.
      installed = collect_installed_rows(base, cancellable, installonly_nevras, search_options);
      if (package_query_cancelled(cancellable)) {
        return {};
      }

      std::set<std::string> available_nevras = collect_available_installed_nevras(base, cancellable, installed);
      if (package_query_cancelled(cancellable)) {
        return {};
      }
      annotate_installed_result_with_exact_available_nevras(installed, available_nevras);

      protected_names = collect_self_protected_package_names(base);
      if (search_options.latest_only) {
        auto available_rows =
            collect_available_rows_by_name_arch(base, cancellable, installonly_nevras, search_options);
        if (package_query_cancelled(cancellable)) {
          return {};
        }
        rows = visible_rows_from_maps(std::move(available_rows), installed.rows_by_name_arch, repo_metadata_available);
      } else {
        AvailableViewRows available_rows = collect_available_view_rows(
            base, cancellable, installonly_nevras, search_options, nullptr, nullptr, installed);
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

  // Create identity-only rows first so unavailable metadata cannot hide requested packages.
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

// IMPORTANT: The daemon determines upgrade targets. Only enrich those exact identities with repository metadata.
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

// Update reinstall availability without replacing installed identities so a later local refresh can detect changes.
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
