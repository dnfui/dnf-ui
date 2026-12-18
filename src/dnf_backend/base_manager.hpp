// SPDX-License-Identifier: MIT
#pragma once

#include "dnf_backend/dnf_backend.hpp"

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

#include <gio/gio.h>
namespace libdnf5 {
class Base;
}

// Request repository file-list metadata before the Base loads enabled repositories.
void base_manager_enable_filelists_metadata(libdnf5::Base &base);

// IMPORTANT: Even read-only PackageQuery operations can modify Base internals, so shared Base access is exclusive.
class BaseGuard {
  public:
  explicit BaseGuard(std::unique_lock<std::mutex> &&l)
      : lock(std::move(l))
  {
  }
  BaseGuard(BaseGuard &&) noexcept = default;
  BaseGuard &operator=(BaseGuard &&) noexcept = default;
  BaseGuard(const BaseGuard &) = delete;
  BaseGuard &operator=(const BaseGuard &) = delete;

  private:
  std::unique_lock<std::mutex> lock;
};

// IMPORTANT: Keep the guard alive until all queries and libdnf objects referring to the Base are finished.
// Return copied values, not objects or references tied to the Base.
struct BaseRead {
  libdnf5::Base &base;
  BaseGuard guard;
  BaseRepoState repo_state;
};

// Own a temporary Base that is not stored in the shared cache.
// IMPORTANT: The guard must outlive the Base and its queries. Do not keep another reference to the temporary Base.
struct TemporaryBaseRead {
  std::shared_ptr<libdnf5::Base> base;
  BaseGuard guard;
  BaseRepoState repo_state;
  bool repository_restricted = false;
  bool from_system_cache = false;

  TemporaryBaseRead(std::shared_ptr<libdnf5::Base> &&base_ptr, BaseGuard &&base_guard, BaseRepoState state);
  TemporaryBaseRead(TemporaryBaseRead &&) noexcept = default;
  TemporaryBaseRead &operator=(TemporaryBaseRead &&) noexcept = default;
  TemporaryBaseRead(const TemporaryBaseRead &) = delete;
  TemporaryBaseRead &operator=(const TemporaryBaseRead &) = delete;
  ~TemporaryBaseRead();
};

// IMPORTANT: The manager mutex is not recursive. While holding a read guard, do not call methods that lock it again.
// Release the Base guard before acquiring the installed-state mutex.
class BaseManager {
  public:
  static BaseManager &instance();

  // Acquire the cached Base, initializing it on demand, and hold the lock until the returned guard is destroyed.
  BaseRead acquire_read();
  // Same access, with cancellation while waiting for the lock or initializing the Base.
  // Keep the cancellable alive until the call returns.
  BaseRead acquire_read(GCancellable *cancellable);
  // Load file lists in a temporary Base without replacing the cached Base. Hold the lock through the query.
  // Keep the cancellable alive until the call returns.
  TemporaryBaseRead acquire_filelists_read(GCancellable *cancellable);
  // Hold the lock until the temporary changelog Base is destroyed to avoid overlapping metadata loads.
  // Restrict the live load to the requested repository only when the normal Base has complete metadata.
  // An excluded repository is omitted from the live retry, but remains eligible for cache recovery.
  // Keep the cancellable alive until the call returns.
  TemporaryBaseRead acquire_changelog_read(GCancellable *cancellable,
                                           const std::string &repo_id = {},
                                           const std::string &excluded_repo_id = {});
  // If the system cache could not supply a changelog, try the configured cache without going online.
  std::optional<TemporaryBaseRead> acquire_configured_changelog_cache(GCancellable *cancellable);
  // Read only the rpmdb under the manager lock without invalidating the cached Base.
  TemporaryBaseRead acquire_system_only_read();
  // Invalidate the cached Base and read the rpmdb under one lock without advancing the generation.
  TemporaryBaseRead acquire_system_only_read_after_dropping_cached_base();
  // Build a private system-only Base so history scans do not hold the manager lock.
  // Construction and destruction are serialized.
  // IMPORTANT: Release the last reference outside any BaseManager guard. The deleter acquires the manager lock.
  std::shared_ptr<libdnf5::Base> build_transaction_history_base();

  // NOTE: The generation tracks successful rebuilds, not cache drops or lazy initialization.
  uint64_t current_generation() const
  {
    return generation.load(std::memory_order_relaxed);
  }

  // NOTE: This is the last published repository state, even if the cached Base has since been dropped.
  BaseRepoState current_repo_state() const;

  // Replace the cached Base and advance the generation only after successful loading. Keep the old Base on failure.
  // Keep the cancellable alive until the call returns.
  BaseRepoState rebuild(BaseRefreshMode refresh_mode = BaseRefreshMode::NORMAL,
                        GCancellable *cancellable = nullptr,
                        BaseProgressCallback progress_callback = {});
  // Free cached metadata without changing the generation. The next normal query initializes the Base on demand.
  // Explicit list clearing may trim free heap memory even when no Base remains.
  // If cancellation is observed before the drop, leave the cached Base intact.
  // Keep the cancellable alive until the call returns.
  void drop_cached_base(GCancellable *cancellable = nullptr, bool trim_when_empty = false);

#ifdef DNFUI_BUILD_TESTS
  // Seed the cached Base from the rpmdb only if no cached Base exists.
  void initialize_system_only_base_for_tests();
  bool has_cached_base_for_tests() const;
  // Drop the cached Base and reset the generation between tests.
  void reset_for_tests();
#endif

  private:
  BaseManager() = default;
  BaseManager(const BaseManager &) = delete;
  BaseManager &operator=(const BaseManager &) = delete;

  std::unique_lock<std::mutex> lock_for_changelog(GCancellable *cancellable);
  std::shared_ptr<libdnf5::Base> build_initialized_system_only_base();
  // IMPORTANT: The caller must hold base_mutex while initializing the cached Base.
  void ensure_base_initialized(GCancellable *cancellable = nullptr);

  std::shared_ptr<libdnf5::Base> base_ptr;
  BaseRepoState repo_state = BaseRepoState::LIVE_METADATA;
  // Checked on the first restricted changelog request and reset when the cached Base is replaced.
  std::optional<bool> repository_metadata_complete;

  std::atomic<uint64_t> generation { 0 };

  // Protects cached Base state and serializes Base construction, destruction and guarded queries.
  mutable std::mutex base_mutex;
};
