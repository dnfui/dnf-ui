// SPDX-License-Identifier: MIT
// Shared installed package state for UI classification and protection of the running application.
#include "dnf_backend/dnf_internal.hpp"

#include "dnf_backend/base_manager.hpp"

#include <exception>
#include <filesystem>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <utility>

#ifdef DNFUI_BUILD_TESTS
#include <glib.h>
#endif

#include <libdnf5/rpm/package_query.hpp>
#include <libdnf5/rpm/nevra.hpp>

namespace {

struct InstalledStateSnapshot {
  std::set<std::string> nevras;
  std::map<std::string, PackageRow> rows_by_name_arch;
  std::set<std::string> self_protected_package_names;
};

// Publish identities, row metadata and protected names together under g_installed_mutex.
InstalledStateSnapshot g_installed_state;
std::mutex g_installed_mutex;

static bool
package_spec_matches_protected_name(const std::string &spec, const std::set<std::string> &protected_names)
{
  if (protected_names.count(spec) > 0) {
    return true;
  }

  try {
    for (const auto &nevra : libdnf5::rpm::Nevra::parse(spec)) {
      if (protected_names.count(nevra.get_name()) > 0) {
        return true;
      }
    }
  } catch (const std::exception &) {
    return false;
  }

  return false;
}

// Identify the running executable so protection does not depend on a hard-coded package name.
std::string
self_protected_file_path()
{
  try {
    return std::filesystem::canonical("/proc/self/exe").string();
  } catch (const std::exception &) {
  }

  return {};
}

// The caller holds g_installed_mutex so every part of the resolution uses the same snapshot.
InstalledPackageResolution
resolve_installed_package_locked(const PackageRow &row)
{
  InstalledPackageResolution resolution;
  resolution.exact_installed = g_installed_state.nevras.count(row.nevra) > 0;
  resolution.self_protected = g_installed_state.self_protected_package_names.count(row.name) > 0;

  auto installed_it = g_installed_state.rows_by_name_arch.find(row.name_arch_key());
  if (installed_it != g_installed_state.rows_by_name_arch.end()) {
    resolution.has_installed_row = true;
    resolution.installed_row = installed_it->second;
    resolution.has_installed_name = true;
  } else {
    // The name prefix also finds installed packages with a different architecture.
    auto name_it = g_installed_state.rows_by_name_arch.lower_bound(row.name + "\n");
    resolution.has_installed_name =
        name_it != g_installed_state.rows_by_name_arch.end() && name_it->second.name == row.name;
  }

  if (resolution.exact_installed) {
    // Older parallel installed versions stay installed; only the newest can expose a repository update.
    if (resolution.has_installed_row && libdnf5::rpm::evrcmp(row, resolution.installed_row) < 0) {
      resolution.state = PackageInstallState::INSTALLED;
      return resolution;
    }

    switch (row.repo_candidate_relation) {
    case PackageRepoCandidateRelation::UNKNOWN:
      // Without a successful candidate lookup, show INSTALLED rather than claim the package is local-only.
    case PackageRepoCandidateRelation::SAME:
      resolution.state = PackageInstallState::INSTALLED;
      break;
    case PackageRepoCandidateRelation::NONE:
      resolution.state = PackageInstallState::LOCAL_ONLY;
      break;
    case PackageRepoCandidateRelation::NEWER:
      resolution.state = PackageInstallState::UPGRADEABLE;
      break;
    case PackageRepoCandidateRelation::OLDER:
      resolution.state = PackageInstallState::INSTALLED_NEWER_THAN_REPO;
      break;
    default:
      resolution.state = PackageInstallState::INSTALLED;
      break;
    }
    return resolution;
  }

  if (!resolution.has_installed_row) {
    resolution.state = PackageInstallState::AVAILABLE;
    return resolution;
  }

  // Compare non-installed versions against the newest installed version of the same name and architecture.
  int cmp = libdnf5::rpm::evrcmp(row, resolution.installed_row);
  if (cmp > 0) {
    resolution.state = PackageInstallState::UPGRADEABLE;
  } else if (cmp < 0) {
    resolution.state = PackageInstallState::DOWNGRADEABLE;
  } else {
    resolution.state = PackageInstallState::INSTALLED_NEWER_THAN_REPO;
  }

  return resolution;
}

// A local refresh cannot check repository copies. Preserve reinstall availability only for an unchanged NEVRA.
void
preserve_local_refresh_reinstall_availability_locked(dnf_backend_internal::InstalledQueryResult &installed)
{
  for (auto &[key, row] : installed.rows_by_name_arch) {
    auto old_it = g_installed_state.rows_by_name_arch.find(key);
    if (old_it != g_installed_state.rows_by_name_arch.end() && old_it->second.nevra == row.nevra) {
      row.repo_candidate_exact_available = old_it->second.repo_candidate_exact_available;
    }
  }
}

// The caller holds g_installed_mutex throughout publication.
bool
publish_installed_snapshot_locked(dnf_backend_internal::InstalledQueryResult installed,
                                  std::set<std::string> protected_names,
                                  GCancellable *cancellable = nullptr)
{
  // IMPORTANT: Retain previously discovered protected names even if a later rpmdb lookup finds no owner.
  std::set<std::string> next_protected_names = g_installed_state.self_protected_package_names;
  if (!protected_names.empty()) {
    next_protected_names.insert(protected_names.begin(), protected_names.end());
  }
  // NOTE: Metadata-only changes update the cache without reporting an installed identity or protection change.
  const bool changed = g_installed_state.nevras != installed.nevras ||
      g_installed_state.self_protected_package_names != next_protected_names;
  // IMPORTANT: Check after acquiring the installed-state lock and before replacing any part of the snapshot.
  if (g_cancellable_is_cancelled(cancellable)) {
    throw BaseOperationCancelled("Package query was cancelled.");
  }
  g_installed_state.nevras.swap(installed.nevras);
  g_installed_state.rows_by_name_arch.swap(installed.rows_by_name_arch);
  g_installed_state.self_protected_package_names.swap(next_protected_names);
  return changed;
}

} // namespace

namespace dnf_backend_internal {

std::set<std::string>
collect_self_protected_package_names(libdnf5::Base &base)
{
  std::set<std::string> protected_names;

  const std::string path = self_protected_file_path();
  if (!path.empty()) {
    libdnf5::rpm::PackageQuery query(base);
    query.filter_installed();
    query.filter_file(path);

    for (const auto &pkg : query) {
      protected_names.insert(pkg.get_name());
    }
  }

#ifdef DNFUI_BUILD_TESTS
  // Let tests supply a protected name without depending on which package owns the test executable.
  const char *test_name = g_getenv("DNFUI_TEST_SELF_PROTECTED_PACKAGE_NAME");
  if (test_name && *test_name) {
    protected_names.insert(test_name);
  }
#endif

  return protected_names;
}

// Discover protected names from the rpmdb if none are cached yet.
std::set<std::string>
self_protected_package_name_snapshot()
{
  std::set<std::string> protected_names;
  {
    std::lock_guard<std::mutex> lock(g_installed_mutex);
    protected_names = g_installed_state.self_protected_package_names;
  }

  if (!protected_names.empty()) {
    return protected_names;
  }

  {
    auto read = BaseManager::instance().acquire_system_only_read();
    protected_names = collect_self_protected_package_names(*read.base);
  } // Base read lock released before acquiring g_installed_mutex

  if (!protected_names.empty()) {
    std::lock_guard<std::mutex> lock(g_installed_mutex);
    // Another worker may have discovered protected names while this lookup was running.
    if (g_installed_state.self_protected_package_names.empty()) {
      g_installed_state.self_protected_package_names = protected_names;
    } else {
      protected_names = g_installed_state.self_protected_package_names;
    }
  }

  return protected_names;
}

bool
publish_installed_snapshot(InstalledQueryResult installed,
                           std::set<std::string> protected_names,
                           GCancellable *cancellable)
{
  std::lock_guard<std::mutex> lock(g_installed_mutex);
  return publish_installed_snapshot_locked(std::move(installed), std::move(protected_names), cancellable);
}

bool
publish_local_installed_snapshot(InstalledQueryResult installed, std::set<std::string> protected_names)
{
  std::lock_guard<std::mutex> lock(g_installed_mutex);
  preserve_local_refresh_reinstall_availability_locked(installed);
  return publish_installed_snapshot_locked(std::move(installed), std::move(protected_names));
}

void
update_installed_reinstall_availability(const std::set<std::string> &package_names,
                                        const std::set<std::string> &available_nevras)
{
  std::lock_guard<std::mutex> lock(g_installed_mutex);
  for (auto &entry : g_installed_state.rows_by_name_arch) {
    PackageRow &row = entry.second;
    if (package_names.count(row.name) > 0) {
      row.repo_candidate_exact_available = available_nevras.count(row.nevra) > 0;
    }
  }
}

// Use a temporary system-only Base so reading the rpmdb does not change the mode of future repository queries.
bool
refresh_installed_snapshot(bool drop_cached_base)
{
  InstalledQueryResult installed;
  std::set<std::string> protected_names;
  {
    auto read = drop_cached_base ? BaseManager::instance().acquire_system_only_read_after_dropping_cached_base()
                                 : BaseManager::instance().acquire_system_only_read();
    libdnf5::Base &base = *read.base;
    const DnfBackendSearchOptions search_options {};
    const auto installonly_nevras = collect_installonly_nevras(base, nullptr);
    installed = collect_installed_rows(base, nullptr, installonly_nevras, search_options);
    protected_names = collect_self_protected_package_names(base);
  } // Base read lock released before acquiring g_installed_mutex

  return publish_local_installed_snapshot(std::move(installed), std::move(protected_names));
}

} // namespace dnf_backend_internal

using namespace dnf_backend_internal;

#ifdef DNFUI_BUILD_TESTS
size_t
dnf_backend_installed_snapshot_size_for_tests()
{
  std::lock_guard<std::mutex> lock(g_installed_mutex);
  return g_installed_state.nevras.size();
}

bool
dnf_backend_installed_snapshot_contains_for_tests(const std::string &nevra)
{
  std::lock_guard<std::mutex> lock(g_installed_mutex);
  return g_installed_state.nevras.count(nevra) > 0;
}
#endif

bool
dnf_backend_refresh_installed_snapshot()
{
  return refresh_installed_snapshot(/*drop_cached_base=*/true);
}

bool
dnf_backend_refresh_installed_snapshot_preserving_cached_base()
{
  return refresh_installed_snapshot(/*drop_cached_base=*/false);
}

InstalledPackageResolution
dnf_backend_resolve_installed_package(const PackageRow &row)
{
  std::lock_guard<std::mutex> lock(g_installed_mutex);
  return resolve_installed_package_locked(row);
}

int
dnf_backend_get_install_state_sort_rank(PackageInstallState state)
{
  switch (state) {
  case PackageInstallState::INSTALLED:
    return 0;
  case PackageInstallState::INSTALLED_NEWER_THAN_REPO:
    return 1;
  case PackageInstallState::LOCAL_ONLY:
    return 2;
  case PackageInstallState::UPGRADEABLE:
    return 3;
  case PackageInstallState::DOWNGRADEABLE:
    return 4;
  case PackageInstallState::AVAILABLE:
  default:
    return 5;
  }
}

bool
dnf_backend_is_self_protected_package_name(const std::string &name)
{
  if (name.empty()) {
    return false;
  }

  std::set<std::string> protected_names;
  {
    std::lock_guard<std::mutex> lock(g_installed_mutex);
    protected_names = g_installed_state.self_protected_package_names;
  }

  return protected_names.count(name) > 0;
}

// IMPORTANT: Validate transaction specs independently of UI state so stale or bypassed controls cannot allow
// self-modification.
bool
dnf_backend_is_self_protected_transaction_spec(const std::string &spec)
{
  std::set<std::string> protected_names = self_protected_package_name_snapshot();

  if (protected_names.empty()) {
    return false;
  }

  if (package_spec_matches_protected_name(spec, protected_names)) {
    return true;
  }

  // If direct name matching fails, resolve the spec against installed packages in the rpmdb.
  auto read = BaseManager::instance().acquire_system_only_read();
  libdnf5::Base &base = *read.base;
  libdnf5::rpm::PackageQuery query(base);
  query.filter_installed();
  query.filter_nevra(spec);

  for (const auto &pkg : query) {
    if (protected_names.count(pkg.get_name()) > 0) {
      return true;
    }
  }

  libdnf5::rpm::PackageQuery name_query(base);
  name_query.filter_installed();
  name_query.filter_name(spec, libdnf5::sack::QueryCmp::EQ);

  for (const auto &pkg : name_query) {
    if (protected_names.count(pkg.get_name()) > 0) {
      return true;
    }
  }

  return false;
}

#ifdef DNFUI_BUILD_TESTS
void
dnf_backend_testonly_clear_installed_snapshot()
{
  std::lock_guard<std::mutex> lock(g_installed_mutex);
  g_installed_state = {};
}

void
dnf_backend_testonly_replace_installed_snapshot(const std::set<std::string> &nevras)
{
  std::lock_guard<std::mutex> lock(g_installed_mutex);
  g_installed_state.nevras = nevras;
  g_installed_state.rows_by_name_arch.clear();
  g_installed_state.self_protected_package_names.clear();
}

void
dnf_backend_testonly_replace_installed_snapshot_rows(const std::vector<PackageRow> &rows)
{
  std::lock_guard<std::mutex> lock(g_installed_mutex);
  g_installed_state = {};

  for (const auto &row : rows) {
    g_installed_state.nevras.insert(row.nevra);
    g_installed_state.rows_by_name_arch[row.name_arch_key()] = row;
  }
}

bool
dnf_backend_testonly_publish_installed_snapshot_rows(const std::vector<PackageRow> &rows,
                                                     const std::set<std::string> &protected_names)
{
  InstalledQueryResult installed;
  for (const auto &row : rows) {
    installed.nevras.insert(row.nevra);
    installed.rows_by_name_arch[row.name_arch_key()] = row;
  }

  return publish_installed_snapshot(std::move(installed), protected_names);
}
#endif
