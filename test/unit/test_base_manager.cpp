// SPDX-License-Identifier: MIT
// BaseManager lifecycle and repository loading tests
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "dnf_backend/base_manager.hpp"
#include "dnf_backend/dnf_backend.hpp"
#include "dnf_backend/dnf_internal.hpp"
#include "test_utils.hpp"

#include <libdnf5/conf/const.hpp>
#include <libdnf5/repo/repo.hpp>
#include <libdnf5/repo/repo_sack.hpp>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <memory>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace {

// Create an isolated configuration for a plugin that cannot be loaded.
struct UnloadablePluginConfig {
  std::filesystem::path directory;

  UnloadablePluginConfig()
  {
    gchar *temporary_directory = g_dir_make_tmp("dnfui-plugin-test-XXXXXX", nullptr);
    REQUIRE(temporary_directory != nullptr);
    directory = temporary_directory;
    g_free(temporary_directory);

    std::ofstream config(directory / "dnfui-unloadable.conf");
    config << "[main]\nname=dnfui-unloadable\nenabled=1\n";
    config.close();
    REQUIRE(config.good());
  }

  ~UnloadablePluginConfig()
  {
    std::error_code error;
    std::filesystem::remove_all(directory, error);
  }
};

} // namespace

TEST_CASE_METHOD(ProviderRepositoryFixture, "BaseManager generation increments on rebuild")
{
  auto before = dnf_backend_current_generation();

  dnf_backend_rebuild_metadata(); // metadata reload only, no system modification

  auto after = dnf_backend_current_generation();

  REQUIRE(after > before);
}

TEST_CASE_METHOD(ProviderRepositoryFixture, "BaseManager loads metadata without rebuilding the cached Base")
{
  auto &manager = BaseManager::instance();
  const auto generation = dnf_backend_current_generation();
  REQUIRE_FALSE(manager.has_cached_base_for_tests());

  SECTION("Live metadata")
  {
    REQUIRE(dnf_backend_load_metadata(nullptr) == BaseRepoState::LIVE_METADATA);
    REQUIRE(manager.has_cached_base_for_tests());

    // A second load must reuse the cached Base even if a fresh load would fall back.
    ScopedEnvVar full_failure("DNFUI_TEST_FORCE_FULL_REPO_LOAD_FAILURE", "1");
    ScopedEnvVar cache_failure("DNFUI_TEST_FORCE_CACHEONLY_REPO_LOAD_FAILURE", "1");
    REQUIRE(dnf_backend_load_metadata(nullptr) == BaseRepoState::LIVE_METADATA);
  }

  SECTION("Installed-only fallback")
  {
    ScopedEnvVar full_failure("DNFUI_TEST_FORCE_FULL_REPO_LOAD_FAILURE", "1");
    ScopedEnvVar cache_failure("DNFUI_TEST_FORCE_CACHEONLY_REPO_LOAD_FAILURE", "1");
    REQUIRE(dnf_backend_load_metadata(nullptr) == BaseRepoState::INSTALLED_ONLY);
    REQUIRE(manager.has_cached_base_for_tests());
  }

  SECTION("Cancellation before loading")
  {
    auto cancellable = std::unique_ptr<GCancellable, decltype(&g_object_unref)>(g_cancellable_new(), g_object_unref);
    g_cancellable_cancel(cancellable.get());
    REQUIRE_THROWS_AS(dnf_backend_load_metadata(cancellable.get()), BaseOperationCancelled);
    REQUIRE_FALSE(manager.has_cached_base_for_tests());
  }

  REQUIRE(dnf_backend_current_generation() == generation);
}

// Stop must cancel a rebuild waiting for the lock without waiting for the current reader to finish.
TEST_CASE("BaseManager rebuild can be cancelled while waiting for the Base lock")
{
  ProviderRepositoryFixture fixture;
  auto &manager = BaseManager::instance();
  auto cancellable = std::unique_ptr<GCancellable, decltype(&g_object_unref)>(g_cancellable_new(), g_object_unref);
  GCancellable *cancel_requested = cancellable.get();
  std::promise<void> rebuild_started;
  auto started = rebuild_started.get_future();
  std::future<bool> rebuild;
  std::future_status cancelled_status = std::future_status::timeout;
  libdnf5::Base *original_base = nullptr;
  BaseRepoState original_repo_state = BaseRepoState::LIVE_METADATA;
  const auto original_generation = manager.current_generation();

  {
    auto read = manager.acquire_read();
    original_base = &read.base;
    original_repo_state = read.repo_state;
    rebuild = std::async(std::launch::async, [&manager, &rebuild_started, cancel_requested]() {
      rebuild_started.set_value();
      try {
        manager.rebuild(BaseRefreshMode::NORMAL, cancel_requested);
      } catch (const BaseOperationCancelled &) {
        return true;
      }
      return false;
    });

    // Observe cancellation while the read guard is still held.
    REQUIRE(started.wait_for(std::chrono::seconds(2)) == std::future_status::ready);
    REQUIRE(rebuild.wait_for(std::chrono::milliseconds(50)) == std::future_status::timeout);
    g_cancellable_cancel(cancel_requested);
    cancelled_status = rebuild.wait_for(std::chrono::seconds(2));
  }

  REQUIRE(cancelled_status == std::future_status::ready);
  REQUIRE(rebuild.get());
  REQUIRE_THROWS_AS(manager.acquire_read(cancel_requested), BaseOperationCancelled);
  REQUIRE_THROWS_AS(manager.acquire_filelists_read(cancel_requested), BaseOperationCancelled);
  REQUIRE_THROWS_AS(manager.rebuild(BaseRefreshMode::NORMAL, cancel_requested), BaseOperationCancelled);
  // A cancelled rebuild must leave the published Base and repository state unchanged.
  REQUIRE(manager.current_generation() == original_generation);
  {
    auto read = manager.acquire_read();
    REQUIRE(&read.base == original_base);
    REQUIRE(read.repo_state == original_repo_state);
    libdnf5::rpm::PackageQuery query(read.base);
    query.filter_name("dnfui-filelists-fixture", libdnf5::sack::QueryCmp::EQ);
    REQUIRE(query.size() == 1);
  }
}

TEST_CASE_METHOD(ProviderRepositoryFixture, "Cancelled searches finish before the Base lock is released")
{
  auto &manager = BaseManager::instance();
  const uint64_t original_generation = manager.current_generation();
  DnfBackendSearchOptions options = backend_search_options(false, false);
  std::string term;

  SECTION("Package search")
  {
    term = "dnfui-filelists-fixture";
  }

  SECTION("File search")
  {
    options.mode = DnfBackendSearchMode::FILES;
    term = "file-2";
  }

  auto cancellable = std::unique_ptr<GCancellable, decltype(&g_object_unref)>(g_cancellable_new(), g_object_unref);
  GCancellable *cancel = cancellable.get();
  std::promise<void> worker_started;
  auto started = worker_started.get_future();
  std::future<std::vector<PackageRow>> result;
  std::future_status start_status;
  std::future_status blocked_status;
  std::future_status cancelled_status;

  {
    auto read = manager.acquire_read();
    result = std::async(std::launch::async, [&worker_started, &term, &options, cancel]() {
      worker_started.set_value();
      return dnf_backend_search_package_rows_interruptible(term, options, cancel);
    });

    start_status = started.wait_for(std::chrono::seconds(2));
    blocked_status = result.wait_for(std::chrono::milliseconds(50));
    g_cancellable_cancel(cancel);
    cancelled_status = result.wait_for(std::chrono::seconds(2));
  }

  // Release the guard before joining the worker, even if cancellation failed to unblock it.
  const auto rows = result.get();

  REQUIRE(start_status == std::future_status::ready);
  REQUIRE(blocked_status == std::future_status::timeout);
  REQUIRE(cancelled_status == std::future_status::ready);
  REQUIRE(rows.empty());
  REQUIRE(dnf_backend_installed_snapshot_size_for_tests() == 0);
  REQUIRE(manager.current_generation() == original_generation);

  // Retry without cancellation to check that the backend remains usable.
  const auto retry_rows = dnf_backend_search_package_rows_interruptible(term, options, nullptr);
  REQUIRE_FALSE(retry_rows.empty());
}

TEST_CASE_METHOD(ProviderRepositoryFixture, "Repository changelog reads do not load installed packages")
{
  auto &manager = BaseManager::instance();

  auto check_changelog_base = [&manager](BaseRepoState expected_state) {
    auto read = manager.acquire_changelog_read(nullptr);
    REQUIRE(read.repo_state == expected_state);

    libdnf5::rpm::PackageQuery installed(*read.base);
    installed.filter_installed();
    REQUIRE(installed.empty());

    libdnf5::rpm::PackageQuery available(*read.base);
    available.filter_nevra("dnfui-filelists-fixture-1-1.noarch");
    REQUIRE(available.size() == 1);
    REQUIRE((*available.begin()).get_changelogs().size() == 2);
  };

  SECTION("Live metadata")
  {
    check_changelog_base(BaseRepoState::LIVE_METADATA);
  }

  SECTION("Cached metadata")
  {
    check_changelog_base(BaseRepoState::LIVE_METADATA);
    ScopedEnvVar full_failure("DNFUI_TEST_FORCE_FULL_REPO_LOAD_FAILURE", "1");
    check_changelog_base(BaseRepoState::CACHED_METADATA);
  }

  SECTION("Installed-only fallback")
  {
    ScopedEnvVar full_failure("DNFUI_TEST_FORCE_FULL_REPO_LOAD_FAILURE", "1");
    ScopedEnvVar cache_failure("DNFUI_TEST_FORCE_CACHEONLY_REPO_LOAD_FAILURE", "1");
    auto read = manager.acquire_changelog_read(nullptr);
    REQUIRE(read.repo_state == BaseRepoState::INSTALLED_ONLY);
    libdnf5::rpm::PackageQuery installed(*read.base);
    installed.filter_installed();
    REQUIRE_FALSE(installed.empty());
  }

  REQUIRE_FALSE(manager.has_cached_base_for_tests());
}

TEST_CASE_METHOD(ProviderRepositoryFixture, "Restricted changelog reads leave unrelated repositories unloaded")
{
  std::ofstream config(repo_dir.path / "additional.repo");
  config << "[dnfui-additional]\nname=Additional repository\nbaseurl=" << repo_url << "\nenabled=1\n"
         << "[dnfui-disabled]\nname=Disabled repository\nbaseurl=" << repo_url << "\nenabled=0\n";
  config.close();
  REQUIRE(config.good());

  auto &manager = BaseManager::instance();
  const auto generation = manager.current_generation();
  {
    auto read = manager.acquire_read();
    libdnf5::rpm::PackageQuery packages(read.base);
    packages.filter_nevra("dnfui-filelists-fixture-1-1.noarch");
    REQUIRE(packages.size() == 2);
  }

  {
    auto read = manager.acquire_changelog_read(nullptr, "dnfui-filelists-cache-test");
    REQUIRE(read.repo_state == BaseRepoState::LIVE_METADATA);
    REQUIRE(read.repository_restricted);
    libdnf5::rpm::PackageQuery packages(*read.base);
    packages.filter_available();
    REQUIRE(packages.size() == 1);
    auto pkg = *packages.begin();
    REQUIRE(pkg.get_repo_id() == "dnfui-filelists-cache-test");
    REQUIRE(pkg.get_changelogs().size() == 2);
  }

  {
    auto read = manager.acquire_changelog_read(nullptr, "dnfui-disabled");
    REQUIRE_FALSE(read.repository_restricted);
    libdnf5::rpm::PackageQuery packages(*read.base);
    packages.filter_available();
    REQUIRE(packages.size() == 2);
    packages.filter_repo_id("dnfui-disabled");
    REQUIRE(packages.empty());
  }

  // A failed restricted live load should return cached metadata without restriction.
  {
    ScopedEnvVar full_failure("DNFUI_TEST_FORCE_FULL_REPO_LOAD_FAILURE", "1");
    auto read = manager.acquire_changelog_read(nullptr, "dnfui-filelists-cache-test");
    REQUIRE(read.repo_state == BaseRepoState::CACHED_METADATA);
    REQUIRE_FALSE(read.repository_restricted);
    libdnf5::rpm::PackageQuery packages(*read.base);
    packages.filter_nevra("dnfui-filelists-fixture-1-1.noarch");
    REQUIRE_FALSE(packages.empty());
  }
  REQUIRE(manager.has_cached_base_for_tests());
  REQUIRE(manager.current_generation() == generation);
  {
    auto read = manager.acquire_read();
    libdnf5::rpm::PackageQuery packages(read.base);
    packages.filter_nevra("dnfui-filelists-fixture-1-1.noarch");
    REQUIRE(packages.size() == 2);
  }
}

TEST_CASE_METHOD(ProviderRepositoryFixture, "Package details reads respect cancellation while waiting for metadata")
{
  auto &manager = BaseManager::instance();
  const auto generation = manager.current_generation();
  auto cancellable = std::unique_ptr<GCancellable, decltype(&g_object_unref)>(g_cancellable_new(), g_object_unref);
  GCancellable *cancel = cancellable.get();

  const std::string nevra = "dnfui-filelists-fixture-1-1.noarch";
  const auto context = PackageDetailsContext::SELECTED_VERSION;
  std::function<void()> query;

  SECTION("Package information")
  {
    query = [&]() { dnf_backend_get_package_info_presentation(nevra, context, nullptr, 0, cancel); };
  }
  SECTION("Installed files")
  {
    query = [&]() { dnf_backend_get_installed_package_files(nevra, context, cancel); };
  }
  SECTION("Dependencies")
  {
    query = [&]() { dnf_backend_get_package_deps(nevra, context, nullptr, nullptr, cancel); };
  }
  SECTION("Normal changelog lookup")
  {
    query = [&]() { dnf_backend_get_package_changelog(nevra, cancel); };
  }
  SECTION("Temporary changelog load")
  {
    query = [&]() { auto read = manager.acquire_changelog_read(cancel); };
  }

  std::promise<void> worker_started;
  auto started = worker_started.get_future();
  std::future<bool> result;
  std::future_status start_status;
  std::future_status blocked_status;
  std::future_status cancelled_status;

  {
    auto read = manager.acquire_changelog_read(nullptr);
    REQUIRE(read.base != nullptr);
    result = std::async(std::launch::async, [&worker_started, &query]() {
      worker_started.set_value();
      try {
        query();
      } catch (const BaseOperationCancelled &) {
        return true;
      }
      return false;
    });

    start_status = started.wait_for(std::chrono::seconds(2));
    blocked_status = result.wait_for(std::chrono::milliseconds(50));
    g_cancellable_cancel(cancel);
    cancelled_status = result.wait_for(std::chrono::seconds(2));
  }

  REQUIRE(result.get());
  REQUIRE(start_status == std::future_status::ready);
  REQUIRE(blocked_status == std::future_status::timeout);
  REQUIRE(cancelled_status == std::future_status::ready);
  REQUIRE_THROWS_AS(query(), BaseOperationCancelled);
  REQUIRE_FALSE(manager.has_cached_base_for_tests());
  REQUIRE(manager.current_generation() == generation);
}

// After an upgrade, an incompatible plugin must not prevent DNF UI from reading package data.
TEST_CASE("BaseManager reads package data without loading libdnf5 plugins")
{
  ProviderRepositoryFixture fixture;
  UnloadablePluginConfig config;
  ScopedEnvVar plugin_directory("LIBDNF_PLUGINS_CONFIG_DIR", config.directory.c_str());
  auto &mgr = BaseManager::instance();
  mgr.reset_for_tests();

  // Confirm the fixture actually fails with plugins enabled before testing DNF UI's plugin-free reads.
  {
    libdnf5::Base base;
    base.load_config();
    base.get_config().get_plugins_option().set(true);
    REQUIRE_THROWS_WITH(base.setup(), Catch::Matchers::ContainsSubstring("dnfui-unloadable.conf"));
  }

  SECTION("Search and repository rebuild")
  {
    auto rows = dnf_backend_search_package_rows_interruptible("bash", backend_search_options(false, true), nullptr);
    REQUIRE_FALSE(rows.empty());
    REQUIRE_NOTHROW(mgr.rebuild());
  }

  SECTION("Installed package reads")
  {
    auto rows = dnf_backend_get_installed_package_rows_interruptible(nullptr);
    REQUIRE_FALSE(rows.empty());
  }

  SECTION("History Base")
  {
    REQUIRE(mgr.build_transaction_history_base() != nullptr);
  }

  SECTION("Changelog Base")
  {
    auto read = mgr.acquire_changelog_read(nullptr);
    REQUIRE(read.base != nullptr);
  }

  SECTION("Installed-only fallback")
  {
    ScopedEnvVar full_failure("DNFUI_TEST_FORCE_FULL_REPO_LOAD_FAILURE", "1");
    ScopedEnvVar cache_failure("DNFUI_TEST_FORCE_CACHEONLY_REPO_LOAD_FAILURE", "1");
    REQUIRE(mgr.rebuild() == BaseRepoState::INSTALLED_ONLY);
  }

  mgr.reset_for_tests();
}

// Releasing memory alone must not invalidate previously displayed package data.
TEST_CASE_METHOD(ProviderRepositoryFixture, "BaseManager cache drop keeps generation stable")
{
  auto &mgr = BaseManager::instance();

  REQUIRE(mgr.rebuild() == BaseRepoState::LIVE_METADATA);
  const auto before = dnf_backend_current_generation();
  REQUIRE(before > 0);

  dnf_backend_drop_cached_base();

  REQUIRE_FALSE(mgr.has_cached_base_for_tests());
  REQUIRE(dnf_backend_current_generation() == before);
}

// A newer request may cancel a pending cache drop to retain the Base it needs.
TEST_CASE_METHOD(ProviderRepositoryFixture,
                 "BaseManager cache drop respects cancellation while waiting for the Base lock")
{
  auto &manager = BaseManager::instance();
  manager.initialize_system_only_base_for_tests();
  const auto generation = manager.current_generation();
  auto cancellable = std::unique_ptr<GCancellable, decltype(&g_object_unref)>(g_cancellable_new(), g_object_unref);
  GCancellable *cancel = cancellable.get();

  std::promise<void> worker_started;
  auto started = worker_started.get_future();
  std::future<void> release;
  std::future_status start_status;
  std::future_status blocked_status;
  std::future_status cancelled_status;

  {
    auto read = manager.acquire_read();
    release = std::async(std::launch::async, [&worker_started, cancel]() {
      worker_started.set_value();
      dnf_backend_drop_cached_base(cancel);
    });

    start_status = started.wait_for(std::chrono::seconds(2));
    blocked_status = release.wait_for(std::chrono::milliseconds(50));
    g_cancellable_cancel(cancel);
    cancelled_status = release.wait_for(std::chrono::seconds(2));
  }

  release.get();
  REQUIRE(start_status == std::future_status::ready);
  REQUIRE(blocked_status == std::future_status::timeout);
  REQUIRE(cancelled_status == std::future_status::ready);
  REQUIRE(manager.has_cached_base_for_tests());
  REQUIRE(manager.current_generation() == generation);

  // A drop requested with an already cancelled token must also retain the Base.
  dnf_backend_drop_cached_base(cancel);
  REQUIRE(manager.has_cached_base_for_tests());
  auto uncancelled = std::unique_ptr<GCancellable, decltype(&g_object_unref)>(g_cancellable_new(), g_object_unref);
  dnf_backend_drop_cached_base(uncancelled.get());
  REQUIRE_FALSE(manager.has_cached_base_for_tests());
  REQUIRE(manager.current_generation() == generation);

  // Clear List can request trimming after an earlier query already dropped the Base.
  dnf_backend_drop_cached_base(uncancelled.get(), true);
  REQUIRE_FALSE(manager.has_cached_base_for_tests());
  REQUIRE(manager.current_generation() == generation);
}

// IMPORTANT: Dropping the cached Base and reading installed state must hold the same lock.
TEST_CASE_METHOD(ProviderRepositoryFixture,
                 "BaseManager system-only refresh read drops cached Base before holding the lock")
{
  auto &mgr = BaseManager::instance();

  REQUIRE_NOTHROW(mgr.acquire_read());
  REQUIRE(mgr.has_cached_base_for_tests());

  {
    auto read = mgr.acquire_system_only_read_after_dropping_cached_base();
    REQUIRE(read.base != nullptr);
  }

  REQUIRE_FALSE(mgr.has_cached_base_for_tests());

  std::atomic<bool> reader_started { false };
  std::future<bool> normal_reader;
  {
    auto read = mgr.acquire_system_only_read_after_dropping_cached_base();
    REQUIRE(read.base != nullptr);

    normal_reader = std::async(std::launch::async, [&mgr, &reader_started]() {
      reader_started.store(true, std::memory_order_relaxed);
      auto normal_read = mgr.acquire_read();
      (void)normal_read;
      return true;
    });

    for (int i = 0; i < 50 && !reader_started.load(std::memory_order_relaxed); ++i) {
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    REQUIRE(reader_started.load(std::memory_order_relaxed));
    // Normal queries must not recreate the cached Base until the installed-state read releases its guard.
    REQUIRE(normal_reader.wait_for(std::chrono::milliseconds(50)) == std::future_status::timeout);
  }

  REQUIRE(normal_reader.get());
  REQUIRE(mgr.has_cached_base_for_tests());
}

TEST_CASE_METHOD(ProviderRepositoryFixture,
                 "BaseManager falls back to installed-package-only initialization when repo-backed startup fails")
{
  // Force both live and cached metadata loading to fail to exercise the installed-only fallback.
  ScopedEnvVar force_failure("DNFUI_TEST_FORCE_FULL_REPO_LOAD_FAILURE", "1");
  ScopedEnvVar force_cache_failure("DNFUI_TEST_FORCE_CACHEONLY_REPO_LOAD_FAILURE", "1");
  REQUIRE_NOTHROW(dnf_backend_refresh_installed_snapshot());
  REQUIRE(dnf_backend_installed_snapshot_size_for_tests() > 0);
}

TEST_CASE_METHOD(ProviderRepositoryFixture, "BaseManager rebuild keeps the app usable when repo-backed refresh fails")
{
  auto &mgr = BaseManager::instance();
  REQUIRE_NOTHROW(mgr.acquire_read());
  const auto before = mgr.current_generation();

  {
    ScopedEnvVar force_failure("DNFUI_TEST_FORCE_FULL_REPO_LOAD_FAILURE", "1");
    ScopedEnvVar force_cache_failure("DNFUI_TEST_FORCE_CACHEONLY_REPO_LOAD_FAILURE", "1");
    REQUIRE_NOTHROW(mgr.rebuild());
  }

  REQUIRE(mgr.current_generation() > before);
  REQUIRE_NOTHROW(dnf_backend_refresh_installed_snapshot());
  REQUIRE(dnf_backend_installed_snapshot_size_for_tests() > 0);
}

TEST_CASE_METHOD(ProviderRepositoryFixture, "Provides search works with installed packages offline")
{
  ScopedEnvVar full_failure("DNFUI_TEST_FORCE_FULL_REPO_LOAD_FAILURE", "1");
  ScopedEnvVar cache_failure("DNFUI_TEST_FORCE_CACHEONLY_REPO_LOAD_FAILURE", "1");
  auto &manager = BaseManager::instance();
  auto options = backend_search_options(false, false);
  options.mode = DnfBackendSearchMode::PROVIDES;

  BaseRepoState search_state = BaseRepoState::LIVE_METADATA;
  auto installed = dnf_backend_search_package_rows_interruptible("bash", options, nullptr, &search_state);
  REQUIRE(manager.current_repo_state() == BaseRepoState::INSTALLED_ONLY);
  REQUIRE(search_state == BaseRepoState::INSTALLED_ONLY);
  REQUIRE_FALSE(installed.empty());
  REQUIRE(installed.front().name == "bash");

  auto unavailable = dnf_backend_search_package_rows_interruptible("dnfui-filelists-fixture", options, nullptr);
  REQUIRE(unavailable.empty());
}

// File searches use a temporary Base without changing the normal Base or its metadata configuration.
TEST_CASE("File searches keep filelists separate from normal package queries")
{
  TemporaryTestDirectory repo_dir;
  TemporaryTestDirectory cache_dir;
  TemporaryTestDirectory system_cache_dir;
  const std::string repo_url = std::string("file://") + DNFUI_TEST_PROVIDER_REPO;
  ScopedEnvVar isolated_repos("DNFUI_TEST_REPOS_DIR", repo_dir.path.c_str());
  ScopedEnvVar isolated_cache("DNFUI_TEST_CACHE_DIR", cache_dir.path.c_str());
  ScopedEnvVar isolated_system_cache("DNFUI_TEST_SYSTEM_CACHE_DIR", system_cache_dir.path.c_str());
  ScopedEnvVar fixture_repo("DNFUI_TEST_PROVIDER_REPO_URL", repo_url.c_str());

  libdnf5::Base configured_base;
  configured_base.load_config();
  const auto configured_types = configured_base.get_config().get_optional_metadata_types_option().get_value();
  auto &manager = BaseManager::instance();
  manager.reset_for_tests();
  libdnf5::Base *normal_base = nullptr;
  {
    auto read = manager.acquire_read();
    normal_base = &read.base;
    libdnf5::repo::RepoQuery repositories(read.base);
    repositories.filter_type(libdnf5::repo::Repo::Type::AVAILABLE);
    std::set<std::string> repository_ids;
    for (auto repo : repositories) {
      repository_ids.insert(repo->get_id());
    }
    REQUIRE(repository_ids == std::set<std::string> { "dnfui-filelists-cache-test" });
    REQUIRE(read.base.get_config().get_optional_metadata_types_option().get_value() == configured_types);
  }

  auto rows = dnf_backend_search_package_rows_interruptible(
      "dnfui-filelists-fixture", backend_search_options(false, true), nullptr);
  REQUIRE_FALSE(rows.empty());
  // Respect the user's existing metadata configuration instead of assuming file lists are disabled.
  if (configured_types.count(libdnf5::METADATA_TYPE_FILELISTS) == 0 &&
      configured_types.count(libdnf5::METADATA_TYPE_ALL) == 0) {
    for (const auto &entry : std::filesystem::recursive_directory_iterator(cache_dir.path)) {
      if (entry.path().parent_path().filename() == "repodata") {
        REQUIRE(entry.path().filename().string().find("filelists") == std::string::npos);
      }
    }
  }

  const uint64_t generation = manager.current_generation();
  auto capability_options = backend_search_options(false, false);
  capability_options.mode = DnfBackendSearchMode::PROVIDES;
  auto capability_rows =
      dnf_backend_search_package_rows_interruptible("dnfui-filelists-fixture >= 1", capability_options, nullptr);
  REQUIRE(capability_rows.size() == 1);
  {
    auto read = manager.acquire_read();
    REQUIRE(&read.base == normal_base);
    REQUIRE(read.base.get_config().get_optional_metadata_types_option().get_value() == configured_types);
  }

  auto file_options = backend_search_options(false, false);
  file_options.mode = DnfBackendSearchMode::FILES;
  rows = dnf_backend_search_package_rows_interruptible("file-2", file_options, nullptr);
  REQUIRE(rows.size() == 1);
  REQUIRE(rows[0].name == "dnfui-filelists-fixture");
  REQUIRE(manager.current_generation() == generation);
  {
    ScopedEnvVar offline("DNFUI_TEST_FORCE_FULL_REPO_LOAD_FAILURE", "1");
    BaseRepoState search_state = BaseRepoState::LIVE_METADATA;
    rows = dnf_backend_search_package_rows_interruptible("file-2", file_options, nullptr, &search_state);
    REQUIRE(rows.size() == 1);
    REQUIRE(search_state == BaseRepoState::CACHED_METADATA);
  }

  GCancellable *cancelled = g_cancellable_new();
  g_cancellable_cancel(cancelled);
  rows = dnf_backend_search_package_rows_interruptible("file-2", file_options, cancelled);
  g_object_unref(cancelled);
  REQUIRE(rows.empty());
  {
    auto read = manager.acquire_read();
    REQUIRE(&read.base == normal_base);
    REQUIRE(read.base.get_config().get_optional_metadata_types_option().get_value() == configured_types);
  }

  // A file search must also work before any normal Base has been created.
  manager.reset_for_tests();
  rows = dnf_backend_search_package_rows_interruptible("file-2", file_options, nullptr);
  REQUIRE(rows.size() == 1);
  REQUIRE_FALSE(manager.has_cached_base_for_tests());
}

// File searches try the configured cache first because it may already contain the required file lists.
TEST_CASE("File searches use separate configured and system metadata caches")
{
  TemporaryTestDirectory repo_dir;
  TemporaryTestDirectory cache_dir;
  TemporaryTestDirectory system_cache_dir;
  const std::string repo_url = std::string("file://") + DNFUI_TEST_PROVIDER_REPO;
  ScopedEnvVar isolated_repos("DNFUI_TEST_REPOS_DIR", repo_dir.path.c_str());
  ScopedEnvVar isolated_cache("DNFUI_TEST_CACHE_DIR", cache_dir.path.c_str());
  ScopedEnvVar isolated_system_cache("DNFUI_TEST_SYSTEM_CACHE_DIR", system_cache_dir.path.c_str());
  ScopedEnvVar fixture_repo("DNFUI_TEST_PROVIDER_REPO_URL", repo_url.c_str());
  auto &manager = BaseManager::instance();
  manager.reset_for_tests();
  auto options = backend_search_options(false, false);
  options.mode = DnfBackendSearchMode::FILES;

  SECTION("A previous file search supplies the offline metadata")
  {
    auto rows = dnf_backend_search_package_rows_interruptible("file-2", options, nullptr);
    REQUIRE(rows.size() == 1);
    REQUIRE(std::filesystem::is_empty(system_cache_dir.path));

    ScopedEnvVar offline("DNFUI_TEST_FORCE_FULL_REPO_LOAD_FAILURE", "1");
    rows = dnf_backend_search_package_rows_interruptible("file-2", options, nullptr);
    REQUIRE(rows.size() == 1);
    REQUIRE(rows[0].name == "dnfui-filelists-fixture");
    REQUIRE(std::filesystem::is_empty(system_cache_dir.path));
  }

  SECTION("System metadata remains available when the configured cache is empty")
  {
    {
      libdnf5::Base base;
      base.load_config();
      base.get_config().get_plugins_option().set(false);
      base.get_config().get_cachedir_option().set(system_cache_dir.path.string());
      base_manager_enable_filelists_metadata(base);
      base.setup();
      auto repo_sack = base.get_repo_sack();
      auto repo = repo_sack->create_repo("dnfui-filelists-cache-test");
      repo->get_config().get_baseurl_option().set(std::vector<std::string> { repo_url });
      repo_sack->load_repos(libdnf5::repo::Repo::Type::AVAILABLE);
    }

    REQUIRE(std::filesystem::is_empty(cache_dir.path));
    ScopedEnvVar offline("DNFUI_TEST_FORCE_FULL_REPO_LOAD_FAILURE", "1");
    const auto rows = dnf_backend_search_package_rows_interruptible("file-2", options, nullptr);
    REQUIRE(rows.size() == 1);
    REQUIRE(rows[0].name == "dnfui-filelists-fixture");
    {
      auto read = manager.acquire_read();
      REQUIRE(read.base.get_config().get_cachedir_option().get_value() == system_cache_dir.path.string());
    }
  }

  manager.reset_for_tests();
}

TEST_CASE("BaseManager uses configured and system metadata caches for offline queries")
{
  ProviderRepositoryFixture fixture;
  auto &manager = BaseManager::instance();
  std::filesystem::path expected_cache;

  SECTION("Configured cache contains the repository metadata")
  {
    {
      auto read = manager.acquire_read();
      libdnf5::rpm::PackageQuery query(read.base);
      query.filter_name("dnfui-filelists-fixture", libdnf5::sack::QueryCmp::EQ);
      REQUIRE(query.size() == 1);
      libdnf5::repo::RepoQuery repositories(read.base);
      repositories.filter_type(libdnf5::repo::Repo::Type::AVAILABLE);
      REQUIRE_FALSE(repositories.empty());
      REQUIRE_FALSE((*repositories.begin())->get_metadata_path("primary").empty());
    }
    REQUIRE(std::filesystem::is_empty(fixture.system_cache_dir.path));
    expected_cache = fixture.cache_dir.path;
  }

  SECTION("System cache contains the repository metadata")
  {
    {
      libdnf5::Base base;
      base.load_config();
      base.get_config().get_plugins_option().set(false);
      base.get_config().get_cachedir_option().set(fixture.system_cache_dir.path.string());
      base.setup();
      auto repo_sack = base.get_repo_sack();
      auto repo = repo_sack->create_repo("dnfui-filelists-cache-test");
      repo->get_config().get_baseurl_option().set(std::vector<std::string> { fixture.repo_url });
      repo_sack->load_repos(libdnf5::repo::Repo::Type::AVAILABLE);
    }
    REQUIRE(std::filesystem::is_empty(fixture.cache_dir.path));
    expected_cache = fixture.system_cache_dir.path;
  }

  // Discard the loaded Base so the next query must recover metadata from disk.
  manager.reset_for_tests();
  ScopedEnvVar offline("DNFUI_TEST_FORCE_FULL_REPO_LOAD_FAILURE", "1");
  REQUIRE(manager.rebuild() == BaseRepoState::CACHED_METADATA);
  {
    auto read = manager.acquire_read();
    REQUIRE(read.base.get_config().get_cachedir_option().get_value() == expected_cache.string());
    libdnf5::rpm::PackageQuery query(read.base);
    query.filter_name("dnfui-filelists-fixture", libdnf5::sack::QueryCmp::EQ);
    REQUIRE(query.size() == 1);
  }
}

// Prefer the system cache for normal queries so a partial configured cache does not hide repositories.
TEST_CASE("BaseManager prefers the system cache when the configured cache is partial")
{
  TemporaryTestDirectory repo_dir;
  TemporaryTestDirectory cache_dir;
  TemporaryTestDirectory system_cache_dir;
  const std::string repo_url = std::string("file://") + DNFUI_TEST_PROVIDER_REPO;

  // Allow libdnf5 to skip missing repositories so a partial cache can appear to load successfully.
  std::ofstream repo_config(repo_dir.path / "dnfui-cache-test.repo");
  for (const char *repo_id : { "dnfui-cache-a", "dnfui-cache-b" }) {
    repo_config << '[' << repo_id << "]\nname=" << repo_id << "\nbaseurl=" << repo_url
                << "\nenabled=1\nskip_if_unavailable=1\n";
  }
  repo_config.close();
  REQUIRE(repo_config.good());

  auto populate_cache = [&repo_url](const std::filesystem::path &directory, bool include_second_repo) {
    libdnf5::Base base;
    base.load_config();
    base.get_config().get_plugins_option().set(false);
    base.get_config().get_cachedir_option().set(directory.string());
    base.setup();
    auto repo_sack = base.get_repo_sack();
    auto first_repo = repo_sack->create_repo("dnfui-cache-a");
    first_repo->get_config().get_baseurl_option().set(std::vector<std::string> { repo_url });
    if (include_second_repo) {
      auto second_repo = repo_sack->create_repo("dnfui-cache-b");
      second_repo->get_config().get_baseurl_option().set(std::vector<std::string> { repo_url });
    }
    repo_sack->load_repos(libdnf5::repo::Repo::Type::AVAILABLE);
  };
  populate_cache(cache_dir.path, false);
  populate_cache(system_cache_dir.path, true);

  ScopedEnvVar isolated_repos("DNFUI_TEST_REPOS_DIR", repo_dir.path.c_str());
  ScopedEnvVar isolated_cache("DNFUI_TEST_CACHE_DIR", cache_dir.path.c_str());
  ScopedEnvVar isolated_system_cache("DNFUI_TEST_SYSTEM_CACHE_DIR", system_cache_dir.path.c_str());
  ScopedEnvVar offline("DNFUI_TEST_FORCE_FULL_REPO_LOAD_FAILURE", "1");
  auto &manager = BaseManager::instance();
  manager.reset_for_tests();

  REQUIRE(manager.rebuild() == BaseRepoState::CACHED_METADATA);
  {
    auto read = manager.acquire_read();
    REQUIRE(read.base.get_config().get_cachedir_option().get_value() == system_cache_dir.path.string());
    libdnf5::repo::RepoQuery repositories(read.base);
    repositories.filter_enabled(true);
    repositories.filter_type(libdnf5::repo::Repo::Type::AVAILABLE);
    std::set<std::string> loaded_repositories;
    for (auto repo : repositories) {
      if (!repo->get_metadata_path("primary").empty()) {
        loaded_repositories.insert(repo->get_id());
      }
    }
    REQUIRE(loaded_repositories == std::set<std::string> { "dnfui-cache-a", "dnfui-cache-b" });
  }
  manager.reset_for_tests();
}

TEST_CASE("BaseManager uses installed-only mode when metadata caches are empty")
{
  ProviderRepositoryFixture fixture;
  ScopedEnvVar offline("DNFUI_TEST_FORCE_FULL_REPO_LOAD_FAILURE", "1");
  auto &manager = BaseManager::instance();

  REQUIRE(std::filesystem::is_empty(fixture.cache_dir.path));
  REQUIRE(std::filesystem::is_empty(fixture.system_cache_dir.path));
  REQUIRE(manager.rebuild() == BaseRepoState::INSTALLED_ONLY);
  auto read = manager.acquire_read();
  REQUIRE(read.repo_state == BaseRepoState::INSTALLED_ONLY);
  libdnf5::rpm::PackageQuery query(read.base);
  query.filter_installed();
  REQUIRE_FALSE(query.empty());
}

// Missing file lists must not prevent ordinary package and capability searches using cached metadata.
// IMPORTANT: File searches must report missing metadata rather than return incomplete results.
TEST_CASE("BaseManager preserves offline cached packages without cached filelists")
{
  TemporaryTestDirectory repo_dir;
  TemporaryTestDirectory cache_dir;
  TemporaryTestDirectory system_cache_dir;
  const std::string repo_url = std::string("file://") + DNFUI_TEST_PROVIDER_REPO;

  {
    // Populate the cache without optional file lists to simulate offline use after ordinary queries.
    libdnf5::Base base;
    base.load_config();
    base.get_config().get_plugins_option().set(false);
    base.get_config().get_cachedir_option().set(cache_dir.path.string());
    base.get_config().get_optional_metadata_types_option().set(std::set<std::string> {});
    base.setup();
    auto sack = base.get_repo_sack();
    auto repo = sack->create_repo("dnfui-filelists-cache-test");
    repo->get_config().get_baseurl_option().set(std::vector<std::string> { repo_url });
    sack->load_repos(libdnf5::repo::Repo::Type::AVAILABLE);

    libdnf5::rpm::PackageQuery query(base);
    query.filter_name("dnfui-filelists-fixture", libdnf5::sack::QueryCmp::EQ);
    REQUIRE(query.size() == 1);
  }

  auto &manager = BaseManager::instance();
  manager.reset_for_tests();
  {
    ScopedEnvVar isolated_repos("DNFUI_TEST_REPOS_DIR", repo_dir.path.c_str());
    ScopedEnvVar isolated_cache("DNFUI_TEST_CACHE_DIR", cache_dir.path.c_str());
    ScopedEnvVar isolated_system_cache("DNFUI_TEST_SYSTEM_CACHE_DIR", system_cache_dir.path.c_str());
    ScopedEnvVar fixture_repo("DNFUI_TEST_PROVIDER_REPO_URL", repo_url.c_str());
    ScopedEnvVar offline("DNFUI_TEST_FORCE_FULL_REPO_LOAD_FAILURE", "1");

    REQUIRE(manager.rebuild() == BaseRepoState::CACHED_METADATA);

    auto rows = dnf_backend_search_package_rows_interruptible(
        "dnfui-filelists-fixture", backend_search_options(false, true), nullptr);
    REQUIRE_FALSE(rows.empty());

    auto capability_options = backend_search_options(false, false);
    capability_options.mode = DnfBackendSearchMode::PROVIDES;
    BaseRepoState search_state = BaseRepoState::LIVE_METADATA;
    auto capability_rows = dnf_backend_search_package_rows_interruptible(
        "dnfui-filelists-fixture >= 1", capability_options, nullptr, &search_state);
    REQUIRE(capability_rows.size() == 1);
    REQUIRE(capability_rows[0].name == "dnfui-filelists-fixture");
    REQUIRE(search_state == BaseRepoState::CACHED_METADATA);

    auto file_options = backend_search_options(false, false);
    file_options.mode = DnfBackendSearchMode::FILES;
    REQUIRE_THROWS_WITH(dnf_backend_search_package_rows_interruptible("file-2", file_options, nullptr),
                        Catch::Matchers::ContainsSubstring("file lists"));
  }
  manager.reset_for_tests();
}

// A repository may omit file lists even when explicitly requested. An empty search result would be misleading.
TEST_CASE("File searches reject repositories that omit filelists metadata")
{
  TemporaryTestDirectory repo_dir;
  TemporaryTestDirectory cache_dir;
  TemporaryTestDirectory system_cache_dir;
  const auto fixture =
      std::filesystem::path(DNFUI_TEST_PROVIDER_REPO).parent_path() / "provider_repo_without_filelists";
  const std::string repo_url = std::string("file://") + fixture.string();
  ScopedEnvVar isolated_repos("DNFUI_TEST_REPOS_DIR", repo_dir.path.c_str());
  ScopedEnvVar isolated_cache("DNFUI_TEST_CACHE_DIR", cache_dir.path.c_str());
  ScopedEnvVar isolated_system_cache("DNFUI_TEST_SYSTEM_CACHE_DIR", system_cache_dir.path.c_str());
  ScopedEnvVar fixture_repo("DNFUI_TEST_PROVIDER_REPO_URL", repo_url.c_str());
  auto &manager = BaseManager::instance();
  manager.reset_for_tests();

  auto options = backend_search_options(false, false);
  options.mode = DnfBackendSearchMode::FILES;
  REQUIRE_THROWS_WITH(dnf_backend_search_package_rows_interruptible("/usr/share/dnfui-review/file-2", options, nullptr),
                      Catch::Matchers::ContainsSubstring("file lists"));
  REQUIRE_FALSE(manager.has_cached_base_for_tests());

  const auto rows = dnf_backend_search_package_rows_interruptible(
      "dnfui-filelists-fixture", backend_search_options(false, true), nullptr);
  REQUIRE(rows.size() == 1);
  manager.reset_for_tests();
}
