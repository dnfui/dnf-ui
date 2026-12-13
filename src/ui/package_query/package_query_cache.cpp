// -----------------------------------------------------------------------------
// src/ui/package_query/package_query_cache.cpp
// Package query result cache
// -----------------------------------------------------------------------------
#include "ui/package_query/package_query_cache.hpp"

#include <cstddef>
#include <map>
#include <mutex>

namespace {

constexpr size_t kMaxSearchCacheEntries = 3;

// The backend generation changes when package data is invalidated.
// The cache epoch also allows the UI to invalidate search results without rebuilding the backend.
struct CachedSearchResults {
  uint64_t generation;
  uint64_t cache_epoch;
  uint64_t last_used;
  std::vector<PackageRow> packages;
  bool cached_metadata;
};

using SearchCacheEntries = std::map<std::string, CachedSearchResults>;

struct SearchCacheState {
  std::mutex mutex;
  SearchCacheEntries package_entries;
  SearchCacheEntries provider_entries;
  SearchCacheEntries file_entries;
  uint64_t use_counter = 0;
  uint64_t epoch = 0;
};

static SearchCacheState g_search_cache;

// Give each search mode its own cache limit so file and provider searches do not evict package searches.
static SearchCacheEntries &
package_query_cache_entries_locked(const std::string &key)
{
  if (key.starts_with("provides:")) {
    return g_search_cache.provider_entries;
  }
  if (key.starts_with("files:")) {
    return g_search_cache.file_entries;
  }
  return g_search_cache.package_entries;
}

static void
package_query_cache_prune_locked(SearchCacheEntries &entries)
{
  while (entries.size() > kMaxSearchCacheEntries) {
    auto oldest = entries.begin();
    for (auto it = entries.begin(); it != entries.end(); ++it) {
      if (it->second.last_used < oldest->second.last_used) {
        oldest = it;
      }
    }
    entries.erase(oldest);
  }
}

}

std::string
package_query_cache_key_for(const std::string &term, const DnfBackendSearchOptions &options)
{
  std::string key;
  if (options.mode == DnfBackendSearchMode::PROVIDES) {
    key = "provides:";
  } else if (options.mode == DnfBackendSearchMode::FILES) {
    key = "files:";
  } else {
    key = options.search_in_description ? "desc:" : "name:";
  }
  key += (options.exact_match ? "exact:" : "contains:");
  key += (options.latest_only ? "latest:" : "all:");
  key += term;

  return key;
}

bool
package_query_cache_should_use(const DnfBackendSearchOptions &options)
{
  return options.latest_only;
}

void
package_query_cache_clear()
{
  std::lock_guard<std::mutex> lock(g_search_cache.mutex);
  g_search_cache.package_entries.clear();
  g_search_cache.provider_entries.clear();
  g_search_cache.file_entries.clear();
  g_search_cache.use_counter = 0;
  // IMPORTANT: A search started before this clear must not put its results back into the cache.
  g_search_cache.epoch++;
}

uint64_t
package_query_cache_current_epoch()
{
  std::lock_guard<std::mutex> lock(g_search_cache.mutex);
  return g_search_cache.epoch;
}

bool
package_query_cache_lookup(const std::string &key,
                           uint64_t generation,
                           uint64_t cache_epoch,
                           std::vector<PackageRow> &out_packages,
                           bool *out_cached_metadata)
{
  std::lock_guard<std::mutex> lock(g_search_cache.mutex);
  auto &entries = package_query_cache_entries_locked(key);
  auto it = entries.find(key);
  if (it == entries.end()) {
    return false;
  }

  // NOTE: Releasing loaded backend metadata saves memory but does not invalidate these independently owned rows.
  if (it->second.generation != generation || it->second.cache_epoch != cache_epoch) {
    entries.erase(it);
    return false;
  }

  it->second.last_used = ++g_search_cache.use_counter;
  out_packages = it->second.packages;
  if (out_cached_metadata) {
    *out_cached_metadata = it->second.cached_metadata;
  }
  return true;
}

void
package_query_cache_store(const std::string &key,
                          uint64_t generation,
                          uint64_t cache_epoch,
                          const std::vector<PackageRow> &packages,
                          bool cached_metadata)
{
  std::lock_guard<std::mutex> lock(g_search_cache.mutex);
  if (cache_epoch != g_search_cache.epoch) {
    return;
  }

  auto &entries = package_query_cache_entries_locked(key);
  entries.insert_or_assign(
      key, CachedSearchResults { generation, cache_epoch, ++g_search_cache.use_counter, packages, cached_metadata });
  package_query_cache_prune_locked(entries);
}
