// -----------------------------------------------------------------------------
// src/upgrade/daemon_upgrade_state.hpp
// Shared daemon upgrade snapshot state
// Stores the latest complete upgrade-target result reported by dnf5daemon.
// -----------------------------------------------------------------------------
#pragma once

#include "upgrade/daemon_upgrade_target.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

enum class DaemonUpgradeSnapshotStatus {
  NOT_LOADED,
  REFRESHING,
  READY,
  STALE,
  ERROR,
};

struct DaemonUpgradeSnapshot {
  // Advances only when a complete daemon result is accepted.
  uint64_t generation = 0;
  DaemonUpgradeSnapshotStatus status = DaemonUpgradeSnapshotStatus::NOT_LOADED;
  // An empty map means no upgrades only when status is READY.
  std::map<std::string, DaemonUpgradeTarget> targets_by_name_arch;
};

struct DaemonUpgradeSummary {
  DaemonUpgradeSnapshotStatus status;
  std::size_t target_count;
};

using DaemonUpgradeRefreshId = uint64_t;

enum class DaemonUpgradePublishResult {
  PUBLISHED,
  REFRESH_NO_LONGER_ACTIVE,
  CONFLICTING_TARGETS,
};

// Own a refresh ID across the worker task and its GTK completion.
// IMPORTANT: Destruction abandons an unfinished refresh so discarded results cannot leave the state REFRESHING.
class DaemonUpgradeRefreshOwner {
  public:
  explicit DaemonUpgradeRefreshOwner(DaemonUpgradeRefreshId refresh_id = 0);
  ~DaemonUpgradeRefreshOwner();

  DaemonUpgradeRefreshOwner(const DaemonUpgradeRefreshOwner &) = delete;
  DaemonUpgradeRefreshOwner &operator=(const DaemonUpgradeRefreshOwner &) = delete;
  DaemonUpgradeRefreshOwner(DaemonUpgradeRefreshOwner &&other) noexcept;
  DaemonUpgradeRefreshOwner &operator=(DaemonUpgradeRefreshOwner &&other) noexcept;

  DaemonUpgradeRefreshId id() const;
  // IMPORTANT: Call only after publishing, abandoning or losing ownership of the refresh.
  // This disarms destructor cleanup. It does not change the shared snapshot.
  void close();

  private:
  DaemonUpgradeRefreshId refresh_id = 0;
  bool closed = true;
};

// Thread-safe storage for daemon upgrade targets. Workers fetch data separately and GTK publishes successful results
// after checking cancellation and package state.
// IMPORTANT: Only the active refresh ID may publish success, report failure or abandon a refresh.
// Cancellation abandons that refresh rather than invalidating newer work.
class DaemonUpgradeState {
  public:
  static DaemonUpgradeState &instance();

  DaemonUpgradeSnapshot snapshot() const;
  DaemonUpgradeSummary summary() const;
  // IMPORTANT: Validate displayed targets against their generation before allowing an upgrade action.
  bool is_current_target(const DaemonUpgradeTarget &target, uint64_t generation) const;
  // Return nullopt if another refresh owns the state. Otherwise discard the old targets until publication.
  std::optional<DaemonUpgradeRefreshId> begin_refresh();
  DaemonUpgradePublishResult publish_success(DaemonUpgradeRefreshId refresh_id,
                                             const std::vector<DaemonUpgradeTarget> &targets,
                                             std::string &error_out);
  void publish_failure(DaemonUpgradeRefreshId refresh_id);
  bool abandon_refresh(DaemonUpgradeRefreshId refresh_id);
  // Invalidate all targets and any active refresh when installed or repository state may have changed.
  void mark_stale();

#ifdef DNFUI_BUILD_TESTS
  void reset_for_tests();
#endif

  private:
  DaemonUpgradeState() = default;
  DaemonUpgradeState(const DaemonUpgradeState &) = delete;
  DaemonUpgradeState &operator=(const DaemonUpgradeState &) = delete;

  mutable std::mutex mutex;
  DaemonUpgradeSnapshot current;
  DaemonUpgradeRefreshId next_refresh_id = 1;
  std::optional<DaemonUpgradeRefreshId> active_refresh_id;
};
