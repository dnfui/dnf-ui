// SPDX-License-Identifier: MIT
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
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

// Metadata available to a Base after loading.
// LIVE_METADATA means normal repository loading succeeded.
// CACHED_METADATA means repository metadata was loaded in cache-only mode.
// INSTALLED_ONLY means only the local rpmdb was loaded.
enum class BaseRepoState {
  LIVE_METADATA,
  CACHED_METADATA,
  INSTALLED_ONLY,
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

  TemporaryBaseRead(std::shared_ptr<libdnf5::Base> &&base_ptr, BaseGuard &&base_guard, BaseRepoState state);
  TemporaryBaseRead(TemporaryBaseRead &&) noexcept = default;
  TemporaryBaseRead &operator=(TemporaryBaseRead &&) noexcept = default;
  TemporaryBaseRead(const TemporaryBaseRead &) = delete;
  TemporaryBaseRead &operator=(const TemporaryBaseRead &) = delete;
  ~TemporaryBaseRead();
};

// Requested metadata freshness for Base rebuilds.
// NORMAL follows libdnf metadata expiration rules.
// FORCE_METADATA_CHECK expires existing repository metadata before loading repos.
enum class BaseRefreshMode {
  NORMAL,
  FORCE_METADATA_CHECK,
};

// Distinguish cancellation from a failed load or query.
class BaseOperationCancelled : public std::runtime_error {
  public:
  explicit BaseOperationCancelled(const std::string &message)
      : std::runtime_error(message)
  {
  }
};

// Text reported during repository downloads while the manager lock is held.
// IMPORTANT: Callbacks must not acquire the manager lock or update GTK widgets directly.
using BaseProgressCallback = std::function<void(const std::string &)>;

// IMPORTANT: The manager mutex is not recursive. While holding a read guard, do not call methods that lock it again.
// Release the Base guard before acquiring the installed-state mutex.
class BaseManager {
  public:
  static BaseManager &instance();

  // Load metadata on demand and return its repository state without exposing a read guard.
  // Keep the cancellable alive until the call returns.
  BaseRepoState load_metadata(GCancellable *cancellable);

  // Acquire the cached Base, initializing it on demand, and hold the lock until the returned guard is destroyed.
  BaseRead acquire_read();
  // Same access, with cancellation while waiting for the lock or initializing the Base.
  // Keep the cancellable alive until the call returns.
  BaseRead acquire_read(GCancellable *cancellable);
  // Load file lists in a temporary Base without replacing the cached Base. Hold the lock through the query.
  // Keep the cancellable alive until the call returns.
  TemporaryBaseRead acquire_filelists_read(GCancellable *cancellable);
  // Build a private Base with repository changelog metadata. Serialize construction and destruction, not queries.
  // IMPORTANT: Release the last reference outside any BaseManager guard. The deleter acquires the manager lock.
  std::shared_ptr<libdnf5::Base> build_changelog_base();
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

  std::shared_ptr<libdnf5::Base> build_initialized_system_only_base();
  // IMPORTANT: The caller must hold base_mutex while initializing the cached Base.
  void ensure_base_initialized(GCancellable *cancellable = nullptr);

  std::shared_ptr<libdnf5::Base> base_ptr;
  BaseRepoState repo_state = BaseRepoState::LIVE_METADATA;

  std::atomic<uint64_t> generation { 0 };

  // Protects cached Base state and serializes Base construction, destruction and guarded queries.
  mutable std::mutex base_mutex;
};
