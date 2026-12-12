// -----------------------------------------------------------------------------
// src/ui/package_query/package_query_cache.hpp
// Package query result cache
//
// Stores copies of search results independently of the backend's loaded repository metadata.
// -----------------------------------------------------------------------------
#pragma once

#include "dnf_backend/dnf_backend.hpp"

#include <cstdint>
#include <string>
#include <vector>

std::string package_query_cache_key_for(const std::string &term, const DnfBackendSearchOptions &options);

// All-version searches can return too many rows to retain in the cache.
bool package_query_cache_should_use(const DnfBackendSearchOptions &options);

// Also invalidate results from searches that started before the clear.
void package_query_cache_clear();

// Capture this value before starting a search so its result can be rejected if the cache is cleared meanwhile.
uint64_t package_query_cache_current_epoch();

// Copy matching rows into the output. On a miss, leave the output unchanged and discard any stale entry for the key.
bool package_query_cache_lookup(const std::string &key,
                                uint64_t generation,
                                uint64_t cache_epoch,
                                std::vector<PackageRow> &out_packages,
                                bool *out_cached_metadata = nullptr);

// Keep an independent copy of the rows. Ignore results from searches started before the last cache clear.
void package_query_cache_store(const std::string &key,
                               uint64_t generation,
                               uint64_t cache_epoch,
                               const std::vector<PackageRow> &packages,
                               bool cached_metadata = false);
