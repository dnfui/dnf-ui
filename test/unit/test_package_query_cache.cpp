// SPDX-License-Identifier: MIT
#include <catch2/catch_test_macros.hpp>

#include "dnf_backend/base_manager.hpp"
#include "test_utils.hpp"
#include "ui/package_query/package_query_cache.hpp"

#include <string>
#include <vector>

namespace {

PackageRow
make_cache_row(const std::string &nevra, const std::string &name)
{
  PackageRow row;
  row.nevra = nevra;
  row.name = name;
  row.arch = "x86_64";
  return row;
}

} // namespace

// Search options that affect results must also distinguish cache entries.
TEST_CASE("Package query cache key includes search options")
{
  reset_backend_globals();

  REQUIRE(package_query_cache_key_for("bash", backend_search_options(false, false)) == "name:contains:latest:bash");

  REQUIRE(package_query_cache_key_for("bash", backend_search_options(false, true)) == "name:exact:latest:bash");

  REQUIRE(package_query_cache_key_for("bash", backend_search_options(true, false)) == "desc:contains:latest:bash");

  REQUIRE(package_query_cache_key_for("bash", backend_search_options(true, true)) == "desc:exact:latest:bash");

  REQUIRE(package_query_cache_key_for("bash", backend_search_options(false, false, false)) == "name:contains:all:bash");

  auto provider_options = backend_search_options(false, false);
  provider_options.mode = DnfBackendSearchMode::PROVIDES;
  REQUIRE(package_query_cache_key_for("bash", provider_options) == "provides:contains:latest:bash");

  auto file_options = backend_search_options(false, false);
  file_options.mode = DnfBackendSearchMode::FILES;
  REQUIRE(package_query_cache_key_for("bash", file_options) == "files:contains:latest:bash");
}

TEST_CASE("Package query cache is used only for latest-only searches")
{
  REQUIRE(package_query_cache_should_use(backend_search_options(false, false)));
  REQUIRE_FALSE(package_query_cache_should_use(backend_search_options(false, false, false)));
}

TEST_CASE("Package query cache returns rows for matching key and generation")
{
  package_query_cache_clear();
  const uint64_t cache_epoch = package_query_cache_current_epoch();

  const std::string key = "name:contains:demo";
  std::vector<PackageRow> stored = {
    make_cache_row("demo-1-1.x86_64", "demo"),
    make_cache_row("demo-libs-1-1.x86_64", "demo-libs"),
  };
  std::vector<PackageRow> loaded;
  bool cached_metadata = false;

  package_query_cache_store(key, 7, cache_epoch, stored, true);

  REQUIRE(package_query_cache_lookup(key, 7, cache_epoch, loaded, &cached_metadata));
  REQUIRE(cached_metadata);
  REQUIRE(loaded.size() == 2);
  REQUIRE(loaded[0].nevra == "demo-1-1.x86_64");
  REQUIRE(loaded[1].nevra == "demo-libs-1-1.x86_64");
}

TEST_CASE("Package query cache replaces existing entries")
{
  package_query_cache_clear();
  const uint64_t cache_epoch = package_query_cache_current_epoch();

  const std::string key = "name:contains:demo";
  const std::vector<PackageRow> old_rows = { make_cache_row("demo-1-1.x86_64", "demo") };
  const std::vector<PackageRow> new_rows = { make_cache_row("demo-2-1.x86_64", "demo") };
  std::vector<PackageRow> loaded;
  bool cached_metadata = true;

  package_query_cache_store(key, 7, cache_epoch, old_rows, true);
  package_query_cache_store(key, 8, cache_epoch, new_rows, false);

  REQUIRE(package_query_cache_lookup(key, 8, cache_epoch, loaded, &cached_metadata));
  REQUIRE(loaded.size() == 1);
  REQUIRE(loaded[0].nevra == "demo-2-1.x86_64");
  REQUIRE_FALSE(cached_metadata);
}

// A generation mismatch must discard the entry, not just reject the current lookup.
TEST_CASE("Package query cache rejects and removes stale generations")
{
  package_query_cache_clear();
  const uint64_t cache_epoch = package_query_cache_current_epoch();

  const std::string key = "name:contains:demo";
  std::vector<PackageRow> stored = {
    make_cache_row("demo-1-1.x86_64", "demo"),
  };
  std::vector<PackageRow> loaded;

  package_query_cache_store(key, 7, cache_epoch, stored);

  REQUIRE_FALSE(package_query_cache_lookup(key, 8, cache_epoch, loaded));
  REQUIRE_FALSE(package_query_cache_lookup(key, 7, cache_epoch, loaded));
}

// Clear cached results for all three search modes.
TEST_CASE("Package query cache clear removes stored rows")
{
  package_query_cache_clear();
  const uint64_t cache_epoch = package_query_cache_current_epoch();

  const std::string key = "name:contains:demo";
  std::vector<PackageRow> stored = {
    make_cache_row("demo-1-1.x86_64", "demo"),
  };
  std::vector<PackageRow> loaded;

  package_query_cache_store(key, 7, cache_epoch, stored);
  package_query_cache_store("provides:contains:latest:demo", 7, cache_epoch, stored);
  package_query_cache_store("files:contains:latest:demo", 7, cache_epoch, stored);
  package_query_cache_clear();

  REQUIRE_FALSE(package_query_cache_lookup(key, 7, cache_epoch, loaded));
  REQUIRE_FALSE(package_query_cache_lookup("provides:contains:latest:demo", 7, cache_epoch, loaded));
  REQUIRE_FALSE(package_query_cache_lookup("files:contains:latest:demo", 7, cache_epoch, loaded));
}

TEST_CASE("Package query cache clear advances cache epoch")
{
  package_query_cache_clear();
  const uint64_t before = package_query_cache_current_epoch();

  package_query_cache_clear();

  REQUIRE(package_query_cache_current_epoch() > before);
}

TEST_CASE("Package query cache rejects rows from an older cache epoch")
{
  package_query_cache_clear();
  const uint64_t cache_epoch = package_query_cache_current_epoch();

  const std::string key = "name:contains:demo";
  std::vector<PackageRow> stored = {
    make_cache_row("demo-1-1.x86_64", "demo"),
  };
  std::vector<PackageRow> loaded;

  package_query_cache_store(key, 7, cache_epoch, stored);
  package_query_cache_clear();

  REQUIRE_FALSE(package_query_cache_lookup(key, 7, cache_epoch, loaded));
}

// Cached package rows must remain usable after the shared Base is released.
TEST_CASE("Search cache survives shared Base memory release")
{
  package_query_cache_clear();
  auto &manager = BaseManager::instance();
  manager.reset_for_tests();
  manager.initialize_system_only_base_for_tests();
  REQUIRE(manager.has_cached_base_for_tests());

  const uint64_t cache_epoch = package_query_cache_current_epoch();
  const uint64_t generation = manager.current_generation();

  const std::string key = "name:contains:demo";
  std::vector<PackageRow> stored = {
    make_cache_row("demo-1-1.x86_64", "demo"),
  };
  std::vector<PackageRow> loaded;

  package_query_cache_store(key, generation, cache_epoch, stored);
  manager.drop_cached_base();

  REQUIRE_FALSE(manager.has_cached_base_for_tests());
  REQUIRE(package_query_cache_lookup(key, generation, cache_epoch, loaded));
  REQUIRE(loaded.size() == 1);
  REQUIRE(loaded[0].nevra == "demo-1-1.x86_64");
}

// IMPORTANT: A search started before a cache clear must not repopulate the cache with its old results.
TEST_CASE("Package query cache ignores store requests from an older cache epoch")
{
  package_query_cache_clear();
  const uint64_t stale_epoch = package_query_cache_current_epoch();

  const std::string key = "name:contains:demo";
  std::vector<PackageRow> stored = {
    make_cache_row("demo-1-1.x86_64", "demo"),
  };
  std::vector<PackageRow> loaded;

  package_query_cache_clear();
  const uint64_t current_epoch = package_query_cache_current_epoch();
  REQUIRE(current_epoch > stale_epoch);

  package_query_cache_store(key, 7, stale_epoch, stored);

  REQUIRE_FALSE(package_query_cache_lookup(key, 7, current_epoch, loaded));
}

// Limit retained search results to three entries per mode to bound cache growth.
TEST_CASE("Package query cache evicts oldest entries")
{
  package_query_cache_clear();
  const uint64_t cache_epoch = package_query_cache_current_epoch();

  std::vector<PackageRow> stored = {
    make_cache_row("demo-1-1.x86_64", "demo"),
  };
  std::vector<PackageRow> loaded;

  package_query_cache_store("name:contains:one", 7, cache_epoch, stored);
  package_query_cache_store("name:contains:two", 7, cache_epoch, stored);
  package_query_cache_store("name:contains:three", 7, cache_epoch, stored);
  package_query_cache_store("name:contains:four", 7, cache_epoch, stored);

  REQUIRE_FALSE(package_query_cache_lookup("name:contains:one", 7, cache_epoch, loaded));
  REQUIRE(package_query_cache_lookup("name:contains:two", 7, cache_epoch, loaded));
  REQUIRE(package_query_cache_lookup("name:contains:three", 7, cache_epoch, loaded));
  REQUIRE(package_query_cache_lookup("name:contains:four", 7, cache_epoch, loaded));
}

// Evict the least recently used entry, not necessarily the first one stored.
TEST_CASE("Package query cache lookup updates entry recency")
{
  package_query_cache_clear();
  const uint64_t cache_epoch = package_query_cache_current_epoch();

  std::vector<PackageRow> stored = {
    make_cache_row("demo-1-1.x86_64", "demo"),
  };
  std::vector<PackageRow> loaded;

  package_query_cache_store("name:contains:one", 7, cache_epoch, stored);
  package_query_cache_store("name:contains:two", 7, cache_epoch, stored);
  package_query_cache_store("name:contains:three", 7, cache_epoch, stored);

  REQUIRE(package_query_cache_lookup("name:contains:one", 7, cache_epoch, loaded));

  package_query_cache_store("name:contains:four", 7, cache_epoch, stored);

  REQUIRE(package_query_cache_lookup("name:contains:one", 7, cache_epoch, loaded));
  REQUIRE_FALSE(package_query_cache_lookup("name:contains:two", 7, cache_epoch, loaded));
  REQUIRE(package_query_cache_lookup("name:contains:three", 7, cache_epoch, loaded));
  REQUIRE(package_query_cache_lookup("name:contains:four", 7, cache_epoch, loaded));
}

// Each search mode must retain its own three entries when the other modes fill their caches.
TEST_CASE("Package query cache modes have independent capacity")
{
  package_query_cache_clear();
  const uint64_t epoch = package_query_cache_current_epoch();
  const auto packages = backend_search_options(false, false);
  auto providers = packages;
  providers.mode = DnfBackendSearchMode::PROVIDES;
  auto files = packages;
  files.mode = DnfBackendSearchMode::FILES;
  const std::vector<PackageRow> rows = { make_cache_row("demo-1-1.x86_64", "demo") };
  std::vector<PackageRow> loaded;

  for (const std::string term : { "one", "two", "three" }) {
    package_query_cache_store(package_query_cache_key_for(term, packages), 7, epoch, rows);
  }
  for (const std::string term : { "one", "two", "three", "four" }) {
    package_query_cache_store(package_query_cache_key_for(term, providers), 7, epoch, rows);
    package_query_cache_store(package_query_cache_key_for(term, files), 7, epoch, rows);
  }
  for (const std::string term : { "one", "two", "three" }) {
    REQUIRE(package_query_cache_lookup(package_query_cache_key_for(term, packages), 7, epoch, loaded));
  }
  REQUIRE_FALSE(package_query_cache_lookup(package_query_cache_key_for("one", providers), 7, epoch, loaded));
  REQUIRE_FALSE(package_query_cache_lookup(package_query_cache_key_for("one", files), 7, epoch, loaded));

  for (const std::string term : { "five", "six", "seven", "eight" }) {
    package_query_cache_store(package_query_cache_key_for(term, packages), 7, epoch, rows);
  }
  for (const std::string term : { "two", "three", "four" }) {
    REQUIRE(package_query_cache_lookup(package_query_cache_key_for(term, providers), 7, epoch, loaded));
    REQUIRE(package_query_cache_lookup(package_query_cache_key_for(term, files), 7, epoch, loaded));
  }
  REQUIRE_FALSE(package_query_cache_lookup(package_query_cache_key_for("five", packages), 7, epoch, loaded));
}

// Provider searches must follow the same backend generation and cache epoch rules as package searches.
TEST_CASE("Package query cache validates provider generation and epoch")
{
  package_query_cache_clear();
  const uint64_t epoch = package_query_cache_current_epoch();
  const std::string key = "provides:contains:latest:demo";
  const std::vector<PackageRow> rows = { make_cache_row("demo-1-1.x86_64", "demo") };
  std::vector<PackageRow> loaded;

  package_query_cache_store(key, 7, epoch, rows);
  REQUIRE_FALSE(package_query_cache_lookup(key, 8, epoch, loaded));
  REQUIRE_FALSE(package_query_cache_lookup(key, 7, epoch, loaded));

  package_query_cache_clear();
  const uint64_t new_epoch = package_query_cache_current_epoch();
  package_query_cache_store(key, 7, epoch, rows);
  REQUIRE_FALSE(package_query_cache_lookup(key, 7, new_epoch, loaded));
  package_query_cache_store(key, 7, new_epoch, rows);
  REQUIRE(package_query_cache_lookup(key, 7, new_epoch, loaded));
}
