// SPDX-License-Identifier: MIT
// Installed snapshot, resolution and repository annotation tests
#include <catch2/catch_test_macros.hpp>

#include "dnf_backend/base_manager.hpp"
#include "dnf_backend/dnf_backend.hpp"
#include "dnf_backend/dnf_internal.hpp"
#include "test_utils.hpp"
#include "ui/package_query/package_query_state.hpp"
#include "ui/transaction/pending_transaction_action_rows.hpp"
#include "upgrade/daemon_upgrade_state.hpp"

#include <algorithm>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

TEST_CASE("Installed package cache matches returned list")
{
  reset_backend_globals();

  auto list = dnf_backend_get_installed_package_rows_interruptible(nullptr);

  REQUIRE(list.size() == dnf_backend_installed_snapshot_size_for_tests());

  for (const auto &row : list) {
    REQUIRE(dnf_backend_installed_snapshot_contains_for_tests(row.nevra));
  }
}

TEST_CASE("dnf_backend_refresh_installed_snapshot populates installed snapshot")
{
  reset_backend_globals();

  // Publishing the initial snapshot reports a change. Reading the same installed identities again does not.
  REQUIRE(dnf_backend_refresh_installed_snapshot());
  REQUIRE_FALSE(dnf_backend_refresh_installed_snapshot());

  REQUIRE(dnf_backend_installed_snapshot_size_for_tests() > 0);
}

// Updated metadata must reach the cached rows without signalling a change in installed package identities.
TEST_CASE("Installed snapshot publish ignores metadata-only row changes")
{
  reset_backend_globals();

  PackageRow first;
  first.nevra = "demo-1.0-1.fc44.x86_64";
  first.name = "demo";
  first.arch = "x86_64";
  first.repo = "@System";
  first.summary = "Original summary";

  dnf_backend_internal::InstalledQueryResult first_result;
  first_result.rows = { first };
  first_result.nevras = { first.nevra };
  first_result.rows_by_name_arch.emplace(first.name_arch_key(), first);

  REQUIRE(dnf_backend_internal::publish_installed_snapshot(std::move(first_result), {}));

  PackageRow second = first;
  second.summary = "Updated summary";

  dnf_backend_internal::InstalledQueryResult second_result;
  second_result.rows = { second };
  second_result.nevras = { second.nevra };
  second_result.rows_by_name_arch.emplace(second.name_arch_key(), second);

  REQUIRE_FALSE(dnf_backend_internal::publish_installed_snapshot(std::move(second_result), {}));

  InstalledPackageResolution resolution = dnf_backend_resolve_installed_package(second);
  REQUIRE(resolution.has_installed_row);
  REQUIRE(resolution.installed_row.summary == "Updated summary");
}

TEST_CASE("Cancelled installed snapshot publication preserves existing state")
{
  reset_backend_globals();

  PackageRow original;
  original.nevra = "demo-1-1.x86_64";
  original.name = "demo";
  original.version = "1";
  original.release = "1";
  original.arch = "x86_64";
  original.repo = "@System";
  original.summary = "Original summary";
  REQUIRE(dnf_backend_testonly_publish_installed_snapshot_rows({ original }, { original.name }));

  PackageRow replacement = original;
  replacement.nevra = "demo-2-1.x86_64";
  replacement.version = "2";
  replacement.summary = "Replacement summary";

  dnf_backend_internal::InstalledQueryResult installed;
  installed.nevras = { replacement.nevra };
  installed.rows_by_name_arch.emplace(replacement.name_arch_key(), replacement);

  auto cancellable = std::unique_ptr<GCancellable, decltype(&g_object_unref)>(g_cancellable_new(), g_object_unref);
  g_cancellable_cancel(cancellable.get());
  REQUIRE_THROWS_AS(
      dnf_backend_internal::publish_installed_snapshot(installed, { "another-package" }, cancellable.get()),
      BaseOperationCancelled);

  REQUIRE(dnf_backend_installed_snapshot_size_for_tests() == 1);
  REQUIRE(dnf_backend_installed_snapshot_contains_for_tests(original.nevra));
  REQUIRE_FALSE(dnf_backend_installed_snapshot_contains_for_tests(replacement.nevra));
  auto resolution = dnf_backend_resolve_installed_package(original);
  REQUIRE(resolution.has_installed_row);
  REQUIRE(resolution.installed_row.summary == original.summary);
  REQUIRE(resolution.self_protected);
  PackageRow another;
  another.name = "another-package";
  REQUIRE_FALSE(dnf_backend_resolve_installed_package(another).self_protected);

  // The same scan can be published by an uncancelled request.
  auto active = std::unique_ptr<GCancellable, decltype(&g_object_unref)>(g_cancellable_new(), g_object_unref);
  REQUIRE(dnf_backend_internal::publish_installed_snapshot(std::move(installed), { another.name }, active.get()));
  REQUIRE(dnf_backend_installed_snapshot_contains_for_tests(replacement.nevra));
  REQUIRE_FALSE(dnf_backend_installed_snapshot_contains_for_tests(original.nevra));
  REQUIRE(dnf_backend_resolve_installed_package(another).self_protected);
}

// Reading the rpmdb must work even when neither live nor cached repository metadata can be loaded.
TEST_CASE("Installed package refresh uses a short-lived system-only Base")
{
  reset_backend_globals();

  auto &mgr = BaseManager::instance();
  mgr.reset_for_tests();
  REQUIRE_FALSE(mgr.has_cached_base_for_tests());

  {
    ScopedEnvVar force_failure("DNFUI_TEST_FORCE_FULL_REPO_LOAD_FAILURE", "1");
    ScopedEnvVar force_cache_failure("DNFUI_TEST_FORCE_CACHEONLY_REPO_LOAD_FAILURE", "1");

    REQUIRE_NOTHROW(dnf_backend_refresh_installed_snapshot());
    REQUIRE(dnf_backend_installed_snapshot_size_for_tests() > 0);
    REQUIRE_FALSE(mgr.has_cached_base_for_tests());
  }

  mgr.reset_for_tests();
}

// Periodic installed-state checks must not discard the cached Base used by normal package queries.
TEST_CASE("Installed package refresh can preserve the cached Base")
{
  reset_backend_globals();

  auto &mgr = BaseManager::instance();
  mgr.reset_for_tests();

  REQUIRE_NOTHROW(mgr.acquire_read());
  REQUIRE(mgr.has_cached_base_for_tests());

  REQUIRE_NOTHROW(dnf_backend_refresh_installed_snapshot_preserving_cached_base());
  REQUIRE(dnf_backend_installed_snapshot_size_for_tests() > 0);
  REQUIRE(mgr.has_cached_base_for_tests());

  mgr.reset_for_tests();
}

// Loading metadata for daemon upgrade targets must not publish a new installed snapshot.
TEST_CASE_METHOD(ProviderRepositoryFixture, "Daemon upgrade metadata lookup does not publish installed state")
{
  reset_backend_globals();

  std::vector<PackageRow> rows =
      dnf_backend_get_browse_package_rows_interruptible(backend_search_options(false, false), nullptr);
  std::string target_nevra;
  for (const auto &row : rows) {
    if (row.repo != "@System") {
      target_nevra = row.nevra;
      break;
    }
  }
  REQUIRE(!target_nevra.empty());

  // Browsing populated the snapshot. Clear it to isolate the metadata lookup below.
  reset_backend_globals();
  REQUIRE(dnf_backend_installed_snapshot_size_for_tests() == 0);

  std::vector<PackageRow> metadata_rows = dnf_backend_get_available_package_metadata_by_nevras_interruptible(
      { target_nevra, target_nevra, "dnfui-missing-1-1.noarch" }, nullptr);

  REQUIRE(metadata_rows.size() == 1);
  REQUIRE(metadata_rows.front().nevra == target_nevra);
  REQUIRE(dnf_backend_installed_snapshot_size_for_tests() == 0);
}

// Refreshing reinstall availability must preserve installed identities and survive a subsequent rpmdb scan.
TEST_CASE_METHOD(ProviderRepositoryFixture, "Upgrade reinstall availability keeps installed identities")
{
  reset_backend_globals();

  std::vector<PackageRow> rows =
      dnf_backend_get_browse_package_rows_interruptible(backend_search_options(false, false), nullptr);
  PackageRow installed;
  for (const auto &row : rows) {
    if (row.repo != "@System") {
      installed = row;
      break;
    }
  }
  REQUIRE(!installed.nevra.empty());

  // Treat the fixture package as installed without modifying the real rpmdb.
  installed.repo = "@System";
  installed.repo_candidate_exact_available = false;
  reset_backend_globals();
  REQUIRE(dnf_backend_testonly_publish_installed_snapshot_rows({ installed }, {}));

  dnf_backend_refresh_reinstall_availability_interruptible({ installed.name }, nullptr);

  // A local rpmdb refresh has no repository information and must retain the known exact match.
  dnf_backend_internal::InstalledQueryResult local_refresh;
  local_refresh.rows = { installed };
  local_refresh.nevras = { installed.nevra };
  local_refresh.rows_by_name_arch.emplace(installed.name_arch_key(), installed);
  REQUIRE_FALSE(dnf_backend_internal::publish_local_installed_snapshot(local_refresh, {}));

  InstalledPackageResolution resolution = dnf_backend_resolve_installed_package(installed);
  REQUIRE(resolution.has_installed_row);
  REQUIRE(resolution.installed_row.nevra == installed.nevra);
  REQUIRE(resolution.installed_row.repo_candidate_exact_available);
  REQUIRE(dnf_backend_installed_snapshot_size_for_tests() == 1);

  DaemonUpgradeTarget target;
  target.name = installed.name;
  target.arch = installed.arch;
  target.version = "9999";
  target.release = "1";
  target.nevra = target.name + "-" + target.version + "-" + target.release + "." + target.arch;
  target.full_nevra = target.nevra;
  target.summary = "Available update";

  DaemonUpgradeState &daemon_state = DaemonUpgradeState::instance();
  daemon_state.reset_for_tests();
  auto refresh_id = daemon_state.begin_refresh();
  REQUIRE(refresh_id.has_value());
  std::string error;
  REQUIRE(daemon_state.publish_success(refresh_id.value(), { target }, error) == DaemonUpgradePublishResult::PUBLISHED);
  DaemonUpgradeSnapshot snapshot = daemon_state.snapshot();

  PackageRow update = installed;
  update.nevra = target.nevra;
  update.version = target.version;
  update.release = target.release;
  update.repo = "updates";

  DisplayedPackageQueryState displayed;
  displayed.kind = DisplayedPackageQueryKind::LIST_UPGRADEABLE;
  PendingTransactionSelectionActions actions =
      pending_transaction_actions_for_selection(update, &target, snapshot.generation, displayed, {});
  // Reinstall must target the installed version, not the daemon's newer upgrade target.
  REQUIRE(actions.can_reinstall);
  REQUIRE(actions.installed_action_nevra == installed.nevra);
}

TEST_CASE("Exact installed rows distinguish local-only and repo-backed states")
{
  reset_backend_globals();

  PackageRow row;
  row.nevra = "demo-1-1.x86_64";
  row.name = "demo";
  row.arch = "x86_64";

  dnf_backend_testonly_replace_installed_snapshot({ row.nevra });

  // Unknown repository availability is not evidence that the package is local-only.
  row.repo_candidate_relation = PackageRepoCandidateRelation::UNKNOWN;
  REQUIRE(dnf_backend_resolve_installed_package(row).state == PackageInstallState::INSTALLED);

  row.repo_candidate_relation = PackageRepoCandidateRelation::NONE;
  REQUIRE(dnf_backend_resolve_installed_package(row).state == PackageInstallState::LOCAL_ONLY);

  row.repo_candidate_relation = PackageRepoCandidateRelation::SAME;
  REQUIRE(dnf_backend_resolve_installed_package(row).state == PackageInstallState::INSTALLED);

  row.repo_candidate_relation = PackageRepoCandidateRelation::NEWER;
  REQUIRE(dnf_backend_resolve_installed_package(row).state == PackageInstallState::UPGRADEABLE);

  row.repo_candidate_relation = PackageRepoCandidateRelation::OLDER;
  REQUIRE(dnf_backend_resolve_installed_package(row).state == PackageInstallState::INSTALLED_NEWER_THAN_REPO);
}

// A newer repository candidate is not an update if that version is already installed alongside the older one.
TEST_CASE("Older parallel installed rows do not expose already-installed updates")
{
  reset_backend_globals();

  PackageRow older_row;
  older_row.nevra = "demo-1.0-1.x86_64";
  older_row.name = "demo";
  older_row.version = "1.0";
  older_row.release = "1";
  older_row.arch = "x86_64";
  older_row.repo_candidate_relation = PackageRepoCandidateRelation::NEWER;
  older_row.set_repo_candidate({
      .nevra = "demo-2.0-1.x86_64",
      .version = "2.0",
      .release = "1",
      .is_newest_available = true,
  });

  PackageRow newest_row = older_row;
  newest_row.nevra = "demo-2.0-1.x86_64";
  newest_row.version = "2.0";
  newest_row.repo_candidate_relation = PackageRepoCandidateRelation::SAME;
  newest_row.repo_candidate.reset();

  dnf_backend_testonly_replace_installed_snapshot_rows({ older_row, newest_row });

  InstalledPackageResolution older_resolution = dnf_backend_resolve_installed_package(older_row);
  InstalledPackageResolution newest_resolution = dnf_backend_resolve_installed_package(newest_row);

  REQUIRE(older_resolution.exact_installed);
  REQUIRE(older_resolution.has_installed_row);
  REQUIRE(older_resolution.installed_row.nevra == newest_row.nevra);
  REQUIRE(older_resolution.state == PackageInstallState::INSTALLED);
  REQUIRE(newest_resolution.state == PackageInstallState::INSTALLED);
}

// When several versions are installed, compare the update against the newest installed version.
TEST_CASE("Only newest parallel installed row exposes repository update")
{
  reset_backend_globals();

  PackageRow older_row;
  older_row.nevra = "demo-1.0-1.x86_64";
  older_row.name = "demo";
  older_row.version = "1.0";
  older_row.release = "1";
  older_row.arch = "x86_64";
  older_row.repo_candidate_relation = PackageRepoCandidateRelation::NEWER;
  older_row.set_repo_candidate({
      .nevra = "demo-3.0-1.x86_64",
      .version = "3.0",
      .release = "1",
      .is_newest_available = true,
  });

  PackageRow newest_row = older_row;
  newest_row.nevra = "demo-2.0-1.x86_64";
  newest_row.version = "2.0";

  dnf_backend_testonly_replace_installed_snapshot_rows({ older_row, newest_row });

  InstalledPackageResolution older_resolution = dnf_backend_resolve_installed_package(older_row);
  InstalledPackageResolution newest_resolution = dnf_backend_resolve_installed_package(newest_row);

  REQUIRE(older_resolution.state == PackageInstallState::INSTALLED);
  REQUIRE(newest_resolution.state == PackageInstallState::UPGRADEABLE);
  REQUIRE(newest_resolution.installed_row.nevra == newest_row.nevra);
}

TEST_CASE("Installed package resolution reports exact installed rows")
{
  reset_backend_globals();

  PackageRow row;
  row.nevra = "demo-1.0-1.x86_64";
  row.name = "demo";
  row.version = "1.0";
  row.release = "1";
  row.arch = "x86_64";

  dnf_backend_testonly_replace_installed_snapshot_rows({ row });

  InstalledPackageResolution resolution = dnf_backend_resolve_installed_package(row);

  REQUIRE(resolution.state == PackageInstallState::INSTALLED);
  REQUIRE(resolution.exact_installed);
  REQUIRE(resolution.has_installed_row);
  REQUIRE(resolution.installed_row.nevra == row.nevra);
}

TEST_CASE("Installed package resolution reports available rows")
{
  reset_backend_globals();

  PackageRow row;
  row.nevra = "demo-1.0-1.x86_64";
  row.name = "demo";
  row.version = "1.0";
  row.release = "1";
  row.arch = "x86_64";

  InstalledPackageResolution resolution = dnf_backend_resolve_installed_package(row);

  REQUIRE(resolution.state == PackageInstallState::AVAILABLE);
  REQUIRE_FALSE(resolution.exact_installed);
  REQUIRE_FALSE(resolution.has_installed_row);
}

TEST_CASE("Installed package resolution reports upgradeable rows")
{
  reset_backend_globals();

  PackageRow installed_row;
  installed_row.nevra = "demo-1.0-1.x86_64";
  installed_row.name = "demo";
  installed_row.version = "1.0";
  installed_row.release = "1";
  installed_row.arch = "x86_64";

  PackageRow update_row = installed_row;
  update_row.nevra = "demo-2.0-1.x86_64";
  update_row.version = "2.0";

  dnf_backend_testonly_replace_installed_snapshot_rows({ installed_row });

  InstalledPackageResolution resolution = dnf_backend_resolve_installed_package(update_row);

  REQUIRE(resolution.state == PackageInstallState::UPGRADEABLE);
  REQUIRE_FALSE(resolution.exact_installed);
  REQUIRE(resolution.has_installed_row);
  REQUIRE(resolution.installed_row.nevra == installed_row.nevra);
}

TEST_CASE("Installed package resolution reports downgradeable rows")
{
  reset_backend_globals();

  PackageRow installed_row;
  installed_row.nevra = "demo-2.0-1.x86_64";
  installed_row.name = "demo";
  installed_row.version = "2.0";
  installed_row.release = "1";
  installed_row.arch = "x86_64";

  PackageRow older_repo_row = installed_row;
  older_repo_row.nevra = "demo-1.0-1.x86_64";
  older_repo_row.version = "1.0";

  dnf_backend_testonly_replace_installed_snapshot_rows({ installed_row });

  InstalledPackageResolution resolution = dnf_backend_resolve_installed_package(older_repo_row);

  REQUIRE(resolution.state == PackageInstallState::DOWNGRADEABLE);
  REQUIRE_FALSE(resolution.exact_installed);
  REQUIRE(resolution.has_installed_row);
  REQUIRE(resolution.installed_row.nevra == installed_row.nevra);
}

TEST_CASE("Installed package resolution reports local-only rows")
{
  reset_backend_globals();

  PackageRow row;
  row.nevra = "demo-1.0-1.x86_64";
  row.name = "demo";
  row.version = "1.0";
  row.release = "1";
  row.arch = "x86_64";
  row.repo_candidate_relation = PackageRepoCandidateRelation::NONE;

  dnf_backend_testonly_replace_installed_snapshot_rows({ row });

  InstalledPackageResolution resolution = dnf_backend_resolve_installed_package(row);

  REQUIRE(resolution.state == PackageInstallState::LOCAL_ONLY);
  REQUIRE(resolution.exact_installed);
  REQUIRE(resolution.has_installed_row);
  REQUIRE(resolution.installed_row.nevra == row.nevra);
}

TEST_CASE("Default install state sort keeps installed rows first")
{
  REQUIRE(dnf_backend_get_install_state_sort_rank(PackageInstallState::INSTALLED) <
          dnf_backend_get_install_state_sort_rank(PackageInstallState::LOCAL_ONLY));
  REQUIRE(dnf_backend_get_install_state_sort_rank(PackageInstallState::LOCAL_ONLY) <
          dnf_backend_get_install_state_sort_rank(PackageInstallState::UPGRADEABLE));
  REQUIRE(dnf_backend_get_install_state_sort_rank(PackageInstallState::UPGRADEABLE) <
          dnf_backend_get_install_state_sort_rank(PackageInstallState::DOWNGRADEABLE));
  REQUIRE(dnf_backend_get_install_state_sort_rank(PackageInstallState::DOWNGRADEABLE) <
          dnf_backend_get_install_state_sort_rank(PackageInstallState::AVAILABLE));
}

// Matching the package name and architecture is not enough to establish that a specific version is installed.
TEST_CASE("Exact installed checks use the cached installed NEVRA snapshot")
{
  reset_backend_globals();

  PackageRow exact_row;
  exact_row.nevra = "demo-1.0-1.x86_64";
  exact_row.name = "demo";
  exact_row.arch = "x86_64";

  PackageRow different_row = exact_row;
  different_row.nevra = "demo-2.0-1.x86_64";

  dnf_backend_testonly_replace_installed_snapshot({ exact_row.nevra });

  REQUIRE(dnf_backend_resolve_installed_package(exact_row).exact_installed);
  REQUIRE_FALSE(dnf_backend_resolve_installed_package(different_row).exact_installed);
}

// The available update must resolve to the installed version even though their NEVRAs differ.
TEST_CASE("Installed row lookup resolves upgrade candidates by name and architecture")
{
  reset_backend_globals();

  PackageRow installed_row;
  installed_row.nevra = "demo-1.0-1.x86_64";
  installed_row.name = "demo";
  installed_row.version = "1.0";
  installed_row.release = "1";
  installed_row.arch = "x86_64";

  PackageRow upgrade_row = installed_row;
  upgrade_row.nevra = "demo-2.0-1.x86_64";
  upgrade_row.version = "2.0";

  dnf_backend_testonly_replace_installed_snapshot_rows({ installed_row });

  InstalledPackageResolution resolution = dnf_backend_resolve_installed_package(upgrade_row);
  REQUIRE(resolution.has_installed_row);
  REQUIRE(resolution.installed_row.nevra == installed_row.nevra);
}

TEST_CASE("Installed row annotation records exact available package")
{
  reset_backend_globals();

  PackageRow installed_row;
  installed_row.nevra = "demo-1.0-1.x86_64";
  installed_row.name = "demo";
  installed_row.version = "1.0";
  installed_row.release = "1";
  installed_row.arch = "x86_64";

  PackageRow available_row = installed_row;
  available_row.is_newest_available = true;

  dnf_backend_internal::annotate_installed_row_with_repo_candidate(
      installed_row, { { installed_row.name_arch_key(), available_row } });

  REQUIRE(installed_row.repo_candidate_relation == PackageRepoCandidateRelation::SAME);
  REQUIRE(installed_row.repo_candidate);
  REQUIRE(installed_row.repo_candidate->nevra == installed_row.nevra);
  REQUIRE(installed_row.repo_candidate_exact_available);
}

// Reinstall requires the exact installed NEVRA to be available, not just a newer version of the same package.
TEST_CASE("Installed row annotation rejects newer candidate as exact available package")
{
  reset_backend_globals();

  PackageRow installed_row;
  installed_row.nevra = "demo-1.0-1.x86_64";
  installed_row.name = "demo";
  installed_row.version = "1.0";
  installed_row.release = "1";
  installed_row.arch = "x86_64";

  PackageRow available_row = installed_row;
  available_row.nevra = "demo-2.0-1.x86_64";
  available_row.version = "2.0";
  available_row.is_newest_available = true;

  dnf_backend_internal::annotate_installed_row_with_repo_candidate(
      installed_row, { { installed_row.name_arch_key(), available_row } });

  REQUIRE(installed_row.repo_candidate_relation == PackageRepoCandidateRelation::NEWER);
  REQUIRE(installed_row.repo_candidate);
  REQUIRE(installed_row.repo_candidate->nevra == available_row.nevra);
  REQUIRE_FALSE(installed_row.repo_candidate_exact_available);
}

// A newer candidate must not erase reinstall availability established by an exact NEVRA lookup.
TEST_CASE("Installed row annotation preserves exact availability with newer candidate")
{
  reset_backend_globals();

  PackageRow installed_row;
  installed_row.nevra = "demo-1.0-1.x86_64";
  installed_row.name = "demo";
  installed_row.version = "1.0";
  installed_row.release = "1";
  installed_row.arch = "x86_64";
  installed_row.repo_candidate_exact_available = true;

  PackageRow available_row = installed_row;
  available_row.nevra = "demo-2.0-1.x86_64";
  available_row.version = "2.0";
  available_row.is_newest_available = true;

  dnf_backend_internal::annotate_installed_row_with_repo_candidate(
      installed_row, { { installed_row.name_arch_key(), available_row } });

  REQUIRE(installed_row.repo_candidate_relation == PackageRepoCandidateRelation::NEWER);
  REQUIRE(installed_row.repo_candidate);
  REQUIRE(installed_row.repo_candidate->nevra == available_row.nevra);
  REQUIRE(installed_row.repo_candidate_exact_available);
}

// A filtered candidate list may omit the installed version even when a separate query found an exact match.
TEST_CASE("Installed row annotation preserves exact availability without visible candidate")
{
  reset_backend_globals();

  PackageRow installed_row;
  installed_row.nevra = "demo-1.0-1.x86_64";
  installed_row.name = "demo";
  installed_row.version = "1.0";
  installed_row.release = "1";
  installed_row.arch = "x86_64";
  installed_row.repo_candidate_exact_available = true;

  dnf_backend_internal::annotate_installed_row_with_repo_candidate(installed_row, {});

  REQUIRE(installed_row.repo_candidate_relation == PackageRepoCandidateRelation::NONE);
  REQUIRE(!installed_row.repo_candidate);
  REQUIRE(installed_row.repo_candidate_exact_available);
}

// Failed repository lookup must leave the relation unknown rather than classify installed packages as local-only.
TEST_CASE("Annotation fallback keeps installed rows usable when repo lookup fails")
{
  reset_backend_globals();

  PackageRow row;
  row.nevra = "demo-1.0-1.x86_64";
  row.name = "demo";
  row.arch = "x86_64";

  dnf_backend_testonly_replace_installed_snapshot({ row.nevra });

  dnf_backend_internal::InstalledQueryResult installed;
  installed.rows = { row };
  installed.nevras = { row.nevra };
  installed.rows_by_name_arch.emplace(row.name_arch_key(), row);
  dnf_backend_internal::annotate_installed_result_with_repo_candidates_best_effort(
      installed, nullptr, [](GCancellable *) -> std::map<std::string, PackageRow> {
        throw std::runtime_error("forced annotation failure");
      });

  REQUIRE(installed.rows.size() == 1);
  REQUIRE(installed.rows.front().repo_candidate_relation == PackageRepoCandidateRelation::UNKNOWN);
  REQUIRE(installed.rows_by_name_arch.at(row.name_arch_key()).repo_candidate_relation ==
          PackageRepoCandidateRelation::UNKNOWN);
  REQUIRE(dnf_backend_resolve_installed_package(installed.rows.front()).state == PackageInstallState::INSTALLED);
}
