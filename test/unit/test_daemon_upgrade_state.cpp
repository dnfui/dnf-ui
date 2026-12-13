// SPDX-License-Identifier: MIT
// Shared daemon upgrade state tests
#include <catch2/catch_test_macros.hpp>

#include "upgrade/daemon_upgrade_state.hpp"

#include <optional>
#include <string>
#include <vector>

namespace {

DaemonUpgradeTarget
make_target(const std::string &name, const std::string &arch, const std::string &version, const std::string &full_nevra)
{
  DaemonUpgradeTarget target;
  target.name = name;
  target.arch = arch;
  target.epoch = "0";
  target.version = version;
  target.release = "1.fc44";
  target.nevra = name + "-" + version + "-1.fc44." + arch;
  target.full_nevra = full_nevra;
  target.repo_id = "updates";
  return target;
}

// Each test starts with fresh state because the production singleton persists across test cases.
DaemonUpgradeState &
reset_state()
{
  DaemonUpgradeState &state = DaemonUpgradeState::instance();
  state.reset_for_tests();
  return state;
}

} // namespace

// An empty target map alone does not mean the system is up to date.
TEST_CASE("daemon upgrade state starts as not loaded")
{
  DaemonUpgradeState &state = reset_state();

  DaemonUpgradeSnapshot snapshot = state.snapshot();
  REQUIRE(snapshot.status == DaemonUpgradeSnapshotStatus::NOT_LOADED);
  REQUIRE(snapshot.generation == 0);
  REQUIRE(snapshot.targets_by_name_arch.empty());
}

TEST_CASE("daemon upgrade state rejects overlapping refreshes")
{
  DaemonUpgradeState &state = reset_state();

  std::optional<DaemonUpgradeRefreshId> refresh_id = state.begin_refresh();
  REQUIRE(refresh_id.has_value());
  REQUIRE_FALSE(state.begin_refresh());

  DaemonUpgradeSnapshot snapshot = state.snapshot();
  REQUIRE(snapshot.status == DaemonUpgradeSnapshotStatus::REFRESHING);
  REQUIRE(snapshot.generation == 0);
  REQUIRE(snapshot.targets_by_name_arch.empty());

  const DaemonUpgradeSummary summary = state.summary();
  CHECK(summary.status == DaemonUpgradeSnapshotStatus::REFRESHING);
  CHECK(summary.target_count == 0);
}

TEST_CASE("daemon upgrade state publishes successful targets")
{
  DaemonUpgradeState &state = reset_state();
  std::string error;
  std::vector<DaemonUpgradeTarget> targets {
    make_target("demo", "x86_64", "2.0", "demo-0:2.0-1.fc44.x86_64"),
  };

  std::optional<DaemonUpgradeRefreshId> refresh_id = state.begin_refresh();
  REQUIRE(refresh_id.has_value());
  REQUIRE(state.publish_success(refresh_id.value(), targets, error) == DaemonUpgradePublishResult::PUBLISHED);
  REQUIRE(error.empty());

  DaemonUpgradeSnapshot snapshot = state.snapshot();
  REQUIRE(snapshot.status == DaemonUpgradeSnapshotStatus::READY);
  REQUIRE(snapshot.generation == 1);
  REQUIRE(snapshot.targets_by_name_arch.size() == 1);
  REQUIRE(snapshot.targets_by_name_arch.count("demo\nx86_64") == 1);
  REQUIRE(snapshot.targets_by_name_arch.at("demo\nx86_64").full_nevra == "demo-0:2.0-1.fc44.x86_64");

  const DaemonUpgradeSummary summary = state.summary();
  CHECK(summary.status == DaemonUpgradeSnapshotStatus::READY);
  CHECK(summary.target_count == 1);
}

TEST_CASE("daemon upgrade state validates current targets")
{
  DaemonUpgradeState &state = reset_state();
  std::string error;
  DaemonUpgradeTarget target = make_target("demo", "x86_64", "2.0", "demo-0:2.0-1.fc44.x86_64");
  std::vector<DaemonUpgradeTarget> targets {
    target,
  };

  std::optional<DaemonUpgradeRefreshId> refresh_id = state.begin_refresh();
  REQUIRE(refresh_id.has_value());
  REQUIRE(state.publish_success(refresh_id.value(), targets, error) == DaemonUpgradePublishResult::PUBLISHED);

  DaemonUpgradeSnapshot snapshot = state.snapshot();
  REQUIRE(state.is_current_target(target, snapshot.generation));

  // Matching the name and architecture is insufficient if the exact target or generation differs.
  DaemonUpgradeTarget changed_target = target;
  changed_target.full_nevra = "demo-0:3.0-1.fc44.x86_64";
  REQUIRE_FALSE(state.is_current_target(changed_target, snapshot.generation));
  REQUIRE_FALSE(state.is_current_target(target, snapshot.generation + 1));

  state.mark_stale();
  REQUIRE_FALSE(state.is_current_target(target, snapshot.generation));
}

TEST_CASE("daemon upgrade state publishes empty successful targets")
{
  DaemonUpgradeState &state = reset_state();
  std::string error;

  std::optional<DaemonUpgradeRefreshId> refresh_id = state.begin_refresh();
  REQUIRE(refresh_id.has_value());
  REQUIRE(state.publish_success(refresh_id.value(), {}, error) == DaemonUpgradePublishResult::PUBLISHED);
  REQUIRE(error.empty());

  DaemonUpgradeSnapshot snapshot = state.snapshot();
  REQUIRE(snapshot.status == DaemonUpgradeSnapshotStatus::READY);
  REQUIRE(snapshot.generation == 1);
  REQUIRE(snapshot.targets_by_name_arch.empty());
}

// A failed refresh must not be interpreted as having no available upgrades.
TEST_CASE("daemon upgrade state publishes failure")
{
  DaemonUpgradeState &state = reset_state();

  std::optional<DaemonUpgradeRefreshId> refresh_id = state.begin_refresh();
  REQUIRE(refresh_id.has_value());
  state.publish_failure(refresh_id.value());

  DaemonUpgradeSnapshot snapshot = state.snapshot();
  REQUIRE(snapshot.status == DaemonUpgradeSnapshotStatus::ERROR);
  REQUIRE(snapshot.generation == 0);
  REQUIRE(snapshot.targets_by_name_arch.empty());
}

TEST_CASE("daemon upgrade state marks snapshots stale")
{
  DaemonUpgradeState &state = reset_state();
  std::string error;
  std::vector<DaemonUpgradeTarget> targets {
    make_target("demo", "x86_64", "2.0", "demo-0:2.0-1.fc44.x86_64"),
  };

  std::optional<DaemonUpgradeRefreshId> refresh_id = state.begin_refresh();
  REQUIRE(refresh_id.has_value());
  REQUIRE(state.publish_success(refresh_id.value(), targets, error) == DaemonUpgradePublishResult::PUBLISHED);
  state.mark_stale();

  DaemonUpgradeSnapshot snapshot = state.snapshot();
  REQUIRE(snapshot.status == DaemonUpgradeSnapshotStatus::STALE);
  REQUIRE(snapshot.generation == 1);
  REQUIRE(snapshot.targets_by_name_arch.empty());

  const DaemonUpgradeSummary summary = state.summary();
  CHECK(summary.status == DaemonUpgradeSnapshotStatus::STALE);
  CHECK(summary.target_count == 0);
}

TEST_CASE("daemon upgrade state collapses exact duplicate targets")
{
  DaemonUpgradeState &state = reset_state();
  std::string error;
  std::vector<DaemonUpgradeTarget> targets {
    make_target("demo", "x86_64", "2.0", "demo-0:2.0-1.fc44.x86_64"),
    make_target("demo", "x86_64", "2.0", "demo-0:2.0-1.fc44.x86_64"),
  };

  std::optional<DaemonUpgradeRefreshId> refresh_id = state.begin_refresh();
  REQUIRE(refresh_id.has_value());
  REQUIRE(state.publish_success(refresh_id.value(), targets, error) == DaemonUpgradePublishResult::PUBLISHED);

  DaemonUpgradeSnapshot snapshot = state.snapshot();
  REQUIRE(snapshot.status == DaemonUpgradeSnapshotStatus::READY);
  REQUIRE(snapshot.generation == 1);
  REQUIRE(snapshot.targets_by_name_arch.size() == 1);
}

// Reject conflicting versions without choosing one locally or retaining the old snapshot.
TEST_CASE("daemon upgrade state rejects conflicting duplicate targets")
{
  DaemonUpgradeState &state = reset_state();
  std::string error;
  std::vector<DaemonUpgradeTarget> first_targets {
    make_target("demo", "x86_64", "2.0", "demo-0:2.0-1.fc44.x86_64"),
  };
  std::vector<DaemonUpgradeTarget> conflicting_targets {
    make_target("demo", "x86_64", "2.0", "demo-0:2.0-1.fc44.x86_64"),
    make_target("demo", "x86_64", "3.0", "demo-0:3.0-1.fc44.x86_64"),
  };

  std::optional<DaemonUpgradeRefreshId> first_refresh_id = state.begin_refresh();
  REQUIRE(first_refresh_id.has_value());
  REQUIRE(state.publish_success(first_refresh_id.value(), first_targets, error) ==
          DaemonUpgradePublishResult::PUBLISHED);
  std::optional<DaemonUpgradeRefreshId> second_refresh_id = state.begin_refresh();
  REQUIRE(second_refresh_id.has_value());
  REQUIRE(state.publish_success(second_refresh_id.value(), conflicting_targets, error) ==
          DaemonUpgradePublishResult::CONFLICTING_TARGETS);
  REQUIRE(error.find("demo.x86_64") != std::string::npos);

  DaemonUpgradeSnapshot snapshot = state.snapshot();
  REQUIRE(snapshot.status == DaemonUpgradeSnapshotStatus::ERROR);
  REQUIRE(snapshot.generation == 1);
  REQUIRE(snapshot.targets_by_name_arch.empty());
}

TEST_CASE("daemon upgrade state recovers after error and stale states")
{
  DaemonUpgradeState &state = reset_state();
  std::string error;
  std::vector<DaemonUpgradeTarget> targets {
    make_target("demo", "x86_64", "2.0", "demo-0:2.0-1.fc44.x86_64"),
  };

  std::optional<DaemonUpgradeRefreshId> failed_refresh_id = state.begin_refresh();
  REQUIRE(failed_refresh_id.has_value());
  state.publish_failure(failed_refresh_id.value());
  error = "old error";
  std::optional<DaemonUpgradeRefreshId> error_recovery_id = state.begin_refresh();
  REQUIRE(error_recovery_id.has_value());
  REQUIRE(state.publish_success(error_recovery_id.value(), targets, error) == DaemonUpgradePublishResult::PUBLISHED);
  REQUIRE(error.empty());
  REQUIRE(state.snapshot().status == DaemonUpgradeSnapshotStatus::READY);
  REQUIRE(state.snapshot().generation == 1);

  state.mark_stale();
  std::optional<DaemonUpgradeRefreshId> stale_recovery_id = state.begin_refresh();
  REQUIRE(stale_recovery_id.has_value());
  REQUIRE(state.publish_success(stale_recovery_id.value(), targets, error) == DaemonUpgradePublishResult::PUBLISHED);
  REQUIRE(state.snapshot().status == DaemonUpgradeSnapshotStatus::READY);
  REQUIRE(state.snapshot().generation == 2);
}

TEST_CASE("daemon upgrade state rejects publication after stale")
{
  DaemonUpgradeState &state = reset_state();
  std::string error;
  std::vector<DaemonUpgradeTarget> targets {
    make_target("demo", "x86_64", "2.0", "demo-0:2.0-1.fc44.x86_64"),
  };

  std::optional<DaemonUpgradeRefreshId> refresh_id = state.begin_refresh();
  REQUIRE(refresh_id.has_value());
  state.mark_stale();
  REQUIRE(state.publish_success(refresh_id.value(), targets, error) ==
          DaemonUpgradePublishResult::REFRESH_NO_LONGER_ACTIVE);
  REQUIRE(error.empty());
  state.publish_failure(refresh_id.value());

  DaemonUpgradeSnapshot snapshot = state.snapshot();
  REQUIRE(snapshot.status == DaemonUpgradeSnapshotStatus::STALE);
  REQUIRE(snapshot.generation == 0);
  REQUIRE(snapshot.targets_by_name_arch.empty());
}

TEST_CASE("daemon upgrade state abandons active refresh")
{
  DaemonUpgradeState &state = reset_state();

  std::optional<DaemonUpgradeRefreshId> refresh_id = state.begin_refresh();
  REQUIRE(refresh_id.has_value());
  REQUIRE(state.abandon_refresh(refresh_id.value()));

  DaemonUpgradeSnapshot snapshot = state.snapshot();
  REQUIRE(snapshot.status == DaemonUpgradeSnapshotStatus::NOT_LOADED);
  REQUIRE(snapshot.generation == 0);
  REQUIRE(snapshot.targets_by_name_arch.empty());
}

TEST_CASE("daemon upgrade state allows refresh after abandon")
{
  DaemonUpgradeState &state = reset_state();

  std::optional<DaemonUpgradeRefreshId> refresh_id = state.begin_refresh();
  REQUIRE(refresh_id.has_value());
  REQUIRE(state.abandon_refresh(refresh_id.value()));

  std::optional<DaemonUpgradeRefreshId> next_refresh_id = state.begin_refresh();
  REQUIRE(next_refresh_id.has_value());
  REQUIRE(next_refresh_id.value() != refresh_id.value());
  REQUIRE(state.snapshot().status == DaemonUpgradeSnapshotStatus::REFRESHING);
}

TEST_CASE("daemon upgrade state abandons later refresh as stale")
{
  DaemonUpgradeState &state = reset_state();
  std::string error;
  std::vector<DaemonUpgradeTarget> targets {
    make_target("demo", "x86_64", "2.0", "demo-0:2.0-1.fc44.x86_64"),
  };

  std::optional<DaemonUpgradeRefreshId> first_refresh_id = state.begin_refresh();
  REQUIRE(first_refresh_id.has_value());
  REQUIRE(state.publish_success(first_refresh_id.value(), targets, error) == DaemonUpgradePublishResult::PUBLISHED);

  std::optional<DaemonUpgradeRefreshId> second_refresh_id = state.begin_refresh();
  REQUIRE(second_refresh_id.has_value());
  REQUIRE(state.abandon_refresh(second_refresh_id.value()));

  DaemonUpgradeSnapshot snapshot = state.snapshot();
  REQUIRE(snapshot.status == DaemonUpgradeSnapshotStatus::STALE);
  REQUIRE(snapshot.generation == 1);
  REQUIRE(snapshot.targets_by_name_arch.empty());
}

TEST_CASE("daemon upgrade state rejects old abandon during newer refresh")
{
  DaemonUpgradeState &state = reset_state();

  std::optional<DaemonUpgradeRefreshId> old_refresh_id = state.begin_refresh();
  REQUIRE(old_refresh_id.has_value());
  state.mark_stale();

  std::optional<DaemonUpgradeRefreshId> new_refresh_id = state.begin_refresh();
  REQUIRE(new_refresh_id.has_value());

  REQUIRE_FALSE(state.abandon_refresh(old_refresh_id.value()));
  REQUIRE(state.snapshot().status == DaemonUpgradeSnapshotStatus::REFRESHING);
}

TEST_CASE("daemon upgrade state rejects old success during newer refresh")
{
  DaemonUpgradeState &state = reset_state();
  std::string error;
  std::vector<DaemonUpgradeTarget> old_targets {
    make_target("demo", "x86_64", "2.0", "demo-0:2.0-1.fc44.x86_64"),
  };
  std::vector<DaemonUpgradeTarget> new_targets {
    make_target("demo", "x86_64", "3.0", "demo-0:3.0-1.fc44.x86_64"),
  };

  std::optional<DaemonUpgradeRefreshId> old_refresh_id = state.begin_refresh();
  REQUIRE(old_refresh_id.has_value());
  state.mark_stale();

  std::optional<DaemonUpgradeRefreshId> new_refresh_id = state.begin_refresh();
  REQUIRE(new_refresh_id.has_value());

  REQUIRE(state.publish_success(old_refresh_id.value(), old_targets, error) ==
          DaemonUpgradePublishResult::REFRESH_NO_LONGER_ACTIVE);
  REQUIRE(error.empty());
  REQUIRE(state.snapshot().status == DaemonUpgradeSnapshotStatus::REFRESHING);

  REQUIRE(state.publish_success(new_refresh_id.value(), new_targets, error) == DaemonUpgradePublishResult::PUBLISHED);

  DaemonUpgradeSnapshot snapshot = state.snapshot();
  REQUIRE(snapshot.status == DaemonUpgradeSnapshotStatus::READY);
  REQUIRE(snapshot.generation == 1);
  REQUIRE(snapshot.targets_by_name_arch.at("demo\nx86_64").full_nevra == "demo-0:3.0-1.fc44.x86_64");
}

TEST_CASE("daemon upgrade state ignores old failure during newer refresh")
{
  DaemonUpgradeState &state = reset_state();
  std::string error;
  std::vector<DaemonUpgradeTarget> targets {
    make_target("demo", "x86_64", "3.0", "demo-0:3.0-1.fc44.x86_64"),
  };

  std::optional<DaemonUpgradeRefreshId> old_refresh_id = state.begin_refresh();
  REQUIRE(old_refresh_id.has_value());
  state.mark_stale();

  std::optional<DaemonUpgradeRefreshId> new_refresh_id = state.begin_refresh();
  REQUIRE(new_refresh_id.has_value());

  state.publish_failure(old_refresh_id.value());
  REQUIRE(state.snapshot().status == DaemonUpgradeSnapshotStatus::REFRESHING);

  REQUIRE(state.publish_success(new_refresh_id.value(), targets, error) == DaemonUpgradePublishResult::PUBLISHED);

  DaemonUpgradeSnapshot snapshot = state.snapshot();
  REQUIRE(snapshot.status == DaemonUpgradeSnapshotStatus::READY);
  REQUIRE(snapshot.generation == 1);
  REQUIRE(snapshot.targets_by_name_arch.at("demo\nx86_64").full_nevra == "demo-0:3.0-1.fc44.x86_64");
}

// A conflict in a discarded result must not report an error for the newer refresh.
TEST_CASE("daemon upgrade state reports inactive old conflict during newer refresh")
{
  DaemonUpgradeState &state = reset_state();
  std::string error;
  std::vector<DaemonUpgradeTarget> conflicting_targets {
    make_target("demo", "x86_64", "2.0", "demo-0:2.0-1.fc44.x86_64"),
    make_target("demo", "x86_64", "3.0", "demo-0:3.0-1.fc44.x86_64"),
  };

  std::optional<DaemonUpgradeRefreshId> old_refresh_id = state.begin_refresh();
  REQUIRE(old_refresh_id.has_value());
  state.mark_stale();

  std::optional<DaemonUpgradeRefreshId> new_refresh_id = state.begin_refresh();
  REQUIRE(new_refresh_id.has_value());

  REQUIRE(state.publish_success(old_refresh_id.value(), conflicting_targets, error) ==
          DaemonUpgradePublishResult::REFRESH_NO_LONGER_ACTIVE);
  REQUIRE(error.empty());

  DaemonUpgradeSnapshot snapshot = state.snapshot();
  REQUIRE(snapshot.status == DaemonUpgradeSnapshotStatus::REFRESHING);
  REQUIRE(snapshot.generation == 0);
}

TEST_CASE("daemon upgrade state rejects publication without refresh")
{
  DaemonUpgradeState &state = reset_state();
  std::string error;
  std::vector<DaemonUpgradeTarget> targets {
    make_target("demo", "x86_64", "2.0", "demo-0:2.0-1.fc44.x86_64"),
  };

  REQUIRE(state.publish_success(1, targets, error) == DaemonUpgradePublishResult::REFRESH_NO_LONGER_ACTIVE);
  REQUIRE(error.empty());
  state.publish_failure(1);

  DaemonUpgradeSnapshot snapshot = state.snapshot();
  REQUIRE(snapshot.status == DaemonUpgradeSnapshotStatus::NOT_LOADED);
  REQUIRE(snapshot.generation == 0);
  REQUIRE(snapshot.targets_by_name_arch.empty());
}

TEST_CASE("daemon upgrade refresh owner abandons discarded results")
{
  DaemonUpgradeState &state = reset_state();

  std::optional<DaemonUpgradeRefreshId> refresh_id = state.begin_refresh();
  REQUIRE(refresh_id.has_value());
  // Simulate task data being discarded before its result is published.
  {
    DaemonUpgradeRefreshOwner owner(refresh_id.value());
  }

  DaemonUpgradeSnapshot snapshot = state.snapshot();
  REQUIRE(snapshot.status == DaemonUpgradeSnapshotStatus::NOT_LOADED);
  REQUIRE(state.begin_refresh().has_value());
}

TEST_CASE("daemon upgrade refresh owner keeps accepted results")
{
  DaemonUpgradeState &state = reset_state();
  std::string error;
  std::vector<DaemonUpgradeTarget> targets {
    make_target("demo", "x86_64", "2.0", "demo-0:2.0-1.fc44.x86_64"),
  };

  std::optional<DaemonUpgradeRefreshId> refresh_id = state.begin_refresh();
  REQUIRE(refresh_id.has_value());
  {
    DaemonUpgradeRefreshOwner owner(refresh_id.value());
    REQUIRE(state.publish_success(owner.id(), targets, error) == DaemonUpgradePublishResult::PUBLISHED);
    owner.close();
  }

  DaemonUpgradeSnapshot snapshot = state.snapshot();
  REQUIRE(snapshot.status == DaemonUpgradeSnapshotStatus::READY);
  REQUIRE(snapshot.generation == 1);
  REQUIRE(snapshot.targets_by_name_arch.size() == 1);
}
