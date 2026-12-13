// SPDX-License-Identifier: MIT
#include <catch2/catch_test_macros.hpp>

#include "dnf_backend/dnf_backend.hpp"
#include "test_utils.hpp"
#include "test_package_table_utils.hpp"
#include "ui/package_table/package_table_view_internal.hpp"

#include <memory>
#include <utility>

static PackageRow
make_table_test_row(const std::string &nevra,
                    const std::string &name,
                    const std::string &version,
                    const std::string &release,
                    const std::string &arch,
                    const std::string &epoch = "")
{
  PackageRow row;
  row.nevra = nevra;
  row.name = name;
  row.epoch = epoch;
  row.version = version;
  row.release = release;
  row.arch = arch;
  row.repo = "fedora";
  row.summary = "Test package";
  return row;
}

static PackageItem
make_table_test_item(const PackageRow &row, bool compact_view = true)
{
  PackageItem item {};
  item.row = row;
  InstalledPackageResolution resolution = dnf_backend_resolve_installed_package(item.row);
  package_table_fill_item_display_values(item, resolution, compact_view);
  return item;
}

static int
compare_table_test_rows(PackageTableTestState &state,
                        const PackageRow &left,
                        const PackageRow &right,
                        PackageColumnKind kind)
{
  GObject *left_object = make_package_object(state.context, left);
  GObject *right_object = make_package_object(state.context, right);
  int result =
      package_table_column_sorter_compare(left_object, right_object, GINT_TO_POINTER(static_cast<int>(kind) + 1));
  g_object_unref(left_object);
  g_object_unref(right_object);
  return result;
}

// Package objects must own their metadata whether rows are copied or moved.
TEST_CASE("Package table objects preserve copied and moved package rows")
{
  reset_backend_globals();
  PackageTableTestState state;
  PackageRow row = make_table_test_row("demo-1.0-1.x86_64", "demo", "1.0", "1", "x86_64");
  row.summary = "A package summary long enough to require allocated string storage";
  row.install_size = 4096;

  GObject *copied = make_package_object(state.context, row);
  REQUIRE(row.summary == "A package summary long enough to require allocated string storage");
  GObject *moved = make_package_object(state.context, std::move(row));
  const PackageRow *copied_row = package_row_from_object(copied);
  const PackageRow *moved_row = package_row_from_object(moved);

  REQUIRE(copied_row);
  REQUIRE(moved_row);
  REQUIRE(moved_row->nevra == copied_row->nevra);
  REQUIRE(moved_row->summary == copied_row->summary);
  REQUIRE(moved_row->install_size == copied_row->install_size);
  REQUIRE(moved_row->repo == copied_row->repo);

  g_object_unref(copied);
  g_object_unref(moved);
}

TEST_CASE("Package table quick filter matches name and summary without case sensitivity")
{
  PackageRow row = make_table_test_row("kernel-debug-1.0-1.x86_64", "Kernel-Debug", "1.0", "1", "x86_64");
  row.summary = "Debugging tools for the kernel";

  REQUIRE(package_table_quick_filter_matches(row, "debug"));
  REQUIRE(package_table_quick_filter_matches(row, "tools"));
  REQUIRE(package_table_quick_filter_matches(row, "kernel"));
  REQUIRE_FALSE(package_table_quick_filter_matches(row, "firmware"));
  REQUIRE(package_table_quick_filter_matches(row, ""));
  REQUIRE(package_table_quick_filter_matches(row, nullptr));
}

// An unknown size is blank, but a known size of zero must still be displayed.
TEST_CASE("Package table Size column displays install size")
{
  reset_backend_globals();

  PackageRow row = make_table_test_row("demo-1-1.x86_64", "demo", "1", "1", "x86_64");
  PackageItem item = make_table_test_item(row);
  REQUIRE(package_table_column_text(item, PackageColumnKind::SIZE).empty());

  row.install_size = 0;
  item = make_table_test_item(row);
  char *zero_size = g_format_size(0);
  std::string zero_text = zero_size;
  g_free(zero_size);
  REQUIRE(package_table_column_text(item, PackageColumnKind::SIZE) == zero_text);

  row.install_size = 8 * 1024 * 1024;
  item = make_table_test_item(row);
  char *formatted = g_format_size(*row.install_size);
  std::string expected = formatted;
  g_free(formatted);
  REQUIRE(package_table_column_text(item, PackageColumnKind::SIZE) == expected);
}

// Compact and daemon upgrade rows show the installed size, while exact rows show their own size.
TEST_CASE("Package table Size column uses installed size for upgrade rows")
{
  reset_backend_globals();

  PackageRow installed = make_table_test_row("demo-1-1.x86_64", "demo", "1", "1", "x86_64");
  installed.install_size = 4 * 1024 * 1024;
  PackageRow update = make_table_test_row("demo-2-1.x86_64", "demo", "2", "1", "x86_64");
  update.install_size = 12 * 1024 * 1024;
  update.is_newest_available = true;
  dnf_backend_testonly_replace_installed_snapshot_rows({ installed });

  PackageItem compact = make_table_test_item(update);
  PackageItem exact = make_table_test_item(update, false);

  char *installed_text = g_format_size(*installed.install_size);
  std::string installed_expected = installed_text;
  g_free(installed_text);
  char *candidate_text = g_format_size(*update.install_size);
  std::string candidate_expected = candidate_text;
  g_free(candidate_text);

  REQUIRE(package_table_column_text(compact, PackageColumnKind::SIZE) == installed_expected);
  REQUIRE(package_table_column_text(exact, PackageColumnKind::SIZE) == candidate_expected);

  PackageItem daemon_item {};
  daemon_item.row = update;
  daemon_item.daemon_upgrade = std::make_shared<DaemonUpgradeRowContext>();
  InstalledPackageResolution resolution = dnf_backend_resolve_installed_package(daemon_item.row);
  package_table_fill_item_display_values(daemon_item, resolution, true);
  REQUIRE(package_table_column_text(daemon_item, PackageColumnKind::SIZE) == installed_expected);
}

// Compare bytes rather than formatted size strings. Unknown sizes sort first in ascending order.
TEST_CASE("Package table Size sorter compares numeric values")
{
  reset_backend_globals();
  PackageTableTestState state;

  PackageRow small = make_table_test_row("small-1-1.x86_64", "small", "1", "1", "x86_64");
  PackageRow large = make_table_test_row("large-1-1.x86_64", "large", "1", "1", "x86_64");
  PackageRow unknown = make_table_test_row("unknown-1-1.x86_64", "unknown", "1", "1", "x86_64");
  small.install_size = 9 * 1024 * 1024;
  large.install_size = 10 * 1024 * 1024;

  REQUIRE(compare_table_test_rows(state, small, large, PackageColumnKind::SIZE) < 0);
  REQUIRE(compare_table_test_rows(state, large, small, PackageColumnKind::SIZE) > 0);
  REQUIRE(compare_table_test_rows(state, unknown, small, PackageColumnKind::SIZE) < 0);
}

// Keep the Version column consistent with the Details tab by excluding the release.
TEST_CASE("Package table Version column shows only package version")
{
  reset_backend_globals();

  PackageItem item =
      make_table_test_item(make_table_test_row("demo-1.2.3-4.fc44.x86_64", "demo", "1.2.3", "4.fc44", "x86_64"));

  REQUIRE(package_table_column_text(item, PackageColumnKind::VERSION) == "1.2.3");
}

// A compact update row shows the installed version in the Version column.
TEST_CASE("Package table Version column uses installed version for update rows")
{
  reset_backend_globals();

  PackageRow installed = make_table_test_row("demo-1.2.3-4.fc44.x86_64", "demo", "1.2.3", "4.fc44", "x86_64");
  PackageRow update = make_table_test_row("demo-1.2.4-1.fc44.x86_64", "demo", "1.2.4", "1.fc44", "x86_64");
  update.is_newest_available = true;

  dnf_backend_testonly_replace_installed_snapshot_rows({ installed });

  PackageItem item = make_table_test_item(update);

  REQUIRE(package_table_column_text(item, PackageColumnKind::VERSION) == "1.2.3");
}

TEST_CASE("Package table Update column uses candidate version for update rows")
{
  reset_backend_globals();

  PackageRow installed = make_table_test_row("demo-1.2.3-4.fc44.x86_64", "demo", "1.2.3", "4.fc44", "x86_64");
  PackageRow update = make_table_test_row("demo-1.2.4-1.fc44.x86_64", "demo", "1.2.4", "1.fc44", "x86_64");
  update.is_newest_available = true;

  dnf_backend_testonly_replace_installed_snapshot_rows({ installed });

  PackageItem item = make_table_test_item(update);

  REQUIRE(package_table_column_text(item, PackageColumnKind::UPDATE_VERSION) == "1.2.4");
}

// An available row in all-version mode shows its own metadata and leaves the update columns empty.
TEST_CASE("Package table all-version update row displays selected version")
{
  reset_backend_globals();

  PackageRow installed = make_table_test_row("demo-1.2.3-4.fc44.x86_64", "demo", "1.2.3", "4.fc44", "x86_64");

  PackageRow update = make_table_test_row("demo-1.2.4-1.fc44.x86_64", "demo", "1.2.4", "1.fc44", "x86_64");
  update.repo = "updates";
  update.is_newest_available = true;

  dnf_backend_testonly_replace_installed_snapshot_rows({ installed });

  PackageItem item = make_table_test_item(update, false);

  REQUIRE(package_table_column_text(item, PackageColumnKind::VERSION) == update.version);
  REQUIRE(package_table_column_text(item, PackageColumnKind::RELEASE) == update.release);
  REQUIRE(package_table_column_text(item, PackageColumnKind::UPDATE_VERSION).empty());
  REQUIRE(package_table_column_text(item, PackageColumnKind::UPDATE_RELEASE).empty());
  REQUIRE(package_table_column_text(item, PackageColumnKind::REPO) == update.repo);
}

// In all-version mode, the installed row still shows its update candidate.
TEST_CASE("Package table all-version installed row displays update candidate")
{
  reset_backend_globals();

  PackageRow installed = make_table_test_row("demo-1.2.3-4.fc44.x86_64", "demo", "1.2.3", "4.fc44", "x86_64");
  installed.repo = "@System";
  installed.repo_candidate_relation = PackageRepoCandidateRelation::NEWER;
  installed.set_repo_candidate({
      .nevra = "demo-1.2.4-1.fc44.x86_64",
      .version = "1.2.4",
      .release = "1.fc44",
      .repo = "updates",
      .is_newest_available = true,
  });

  PackageRow update = make_table_test_row("demo-1.2.4-1.fc44.x86_64", "demo", "1.2.4", "1.fc44", "x86_64");
  update.repo = "updates";
  update.is_newest_available = true;

  dnf_backend_testonly_replace_installed_snapshot_rows({ installed });

  PackageItem installed_item = make_table_test_item(installed, false);
  PackageItem update_item = make_table_test_item(update, false);

  REQUIRE(package_table_column_text(installed_item, PackageColumnKind::VERSION) == installed.version);
  REQUIRE(package_table_column_text(installed_item, PackageColumnKind::RELEASE) == installed.release);
  REQUIRE(package_table_column_text(installed_item, PackageColumnKind::UPDATE_VERSION) == update.version);
  REQUIRE(package_table_column_text(installed_item, PackageColumnKind::UPDATE_RELEASE) == update.release);

  REQUIRE(package_table_column_text(update_item, PackageColumnKind::VERSION) == update.version);
  REQUIRE(package_table_column_text(update_item, PackageColumnKind::RELEASE) == update.release);
  REQUIRE(package_table_column_text(update_item, PackageColumnKind::UPDATE_VERSION).empty());
  REQUIRE(package_table_column_text(update_item, PackageColumnKind::UPDATE_RELEASE).empty());
}

TEST_CASE("Package table Update column is empty for normal rows")
{
  reset_backend_globals();

  PackageItem item =
      make_table_test_item(make_table_test_row("demo-1.2.3-4.fc44.x86_64", "demo", "1.2.3", "4.fc44", "x86_64"));

  REQUIRE(package_table_column_text(item, PackageColumnKind::UPDATE_VERSION).empty());
  REQUIRE_FALSE(item.display_values);
}

// Reusing a row without an update must discard its previous display values.
TEST_CASE("Package table clears display values when an update is no longer shown")
{
  reset_backend_globals();

  PackageRow installed = make_table_test_row("demo-1-1.x86_64", "demo", "1", "1", "x86_64");
  installed.repo = "@System";
  installed.install_size = 4096;
  PackageRow update = make_table_test_row("demo-2-1.x86_64", "demo", "2", "1", "x86_64");
  update.repo = "updates";
  update.install_size = 8192;
  update.is_newest_available = true;
  dnf_backend_testonly_replace_installed_snapshot_rows({ installed });

  PackageItem item = make_table_test_item(update);
  REQUIRE(item.display_values);
  REQUIRE(package_table_column_text(item, PackageColumnKind::VERSION) == installed.version);
  REQUIRE(package_table_column_text(item, PackageColumnKind::UPDATE_VERSION) == update.version);
  REQUIRE(package_table_column_text(item, PackageColumnKind::REPO) == update.repo);

  InstalledPackageResolution resolution = dnf_backend_resolve_installed_package(item.row);
  package_table_fill_item_display_values(item, resolution, false);
  REQUIRE_FALSE(item.display_values);
  REQUIRE(package_table_column_text(item, PackageColumnKind::VERSION) == update.version);
  REQUIRE(package_table_column_text(item, PackageColumnKind::UPDATE_VERSION).empty());
  REQUIRE(package_table_column_text(item, PackageColumnKind::REPO) == update.repo);

  package_table_fill_item_display_values(item, resolution, true);
  REQUIRE(item.display_values);
  dnf_backend_testonly_replace_installed_snapshot_rows({});
  resolution = dnf_backend_resolve_installed_package(item.row);
  package_table_fill_item_display_values(item, resolution, true);
  REQUIRE_FALSE(item.display_values);
  REQUIRE(package_table_column_text(item, PackageColumnKind::VERSION) == update.version);
  REQUIRE(package_table_column_text(item, PackageColumnKind::UPDATE_VERSION).empty());
}

TEST_CASE("Package table downgradeable row displays selected version")
{
  reset_backend_globals();

  PackageRow installed = make_table_test_row("demo-2.0-1.fc44.x86_64", "demo", "2.0", "1.fc44", "x86_64");
  PackageRow older = make_table_test_row("demo-1.0-1.fc44.x86_64", "demo", "1.0", "1.fc44", "x86_64");

  dnf_backend_testonly_replace_installed_snapshot_rows({ installed });

  PackageItem item = make_table_test_item(older);

  REQUIRE(package_table_column_text(item, PackageColumnKind::VERSION) == older.version);
  REQUIRE(package_table_column_text(item, PackageColumnKind::RELEASE) == older.release);
  REQUIRE(package_table_column_text(item, PackageColumnKind::UPDATE_VERSION).empty());
  REQUIRE(package_table_column_text(item, PackageColumnKind::UPDATE_RELEASE).empty());
}

// A newer version that is not the latest candidate must retain its own version and release.
TEST_CASE("Package table intermediate update row displays selected version")
{
  reset_backend_globals();

  PackageRow installed = make_table_test_row("demo-1.0-1.fc44.x86_64", "demo", "1.0", "1.fc44", "x86_64");
  PackageRow intermediate = make_table_test_row("demo-2.0-1.fc44.x86_64", "demo", "2.0", "1.fc44", "x86_64");

  dnf_backend_testonly_replace_installed_snapshot_rows({ installed });

  PackageItem item = make_table_test_item(intermediate);

  REQUIRE(package_table_column_text(item, PackageColumnKind::VERSION) == intermediate.version);
  REQUIRE(package_table_column_text(item, PackageColumnKind::RELEASE) == intermediate.release);
  REQUIRE(package_table_column_text(item, PackageColumnKind::UPDATE_VERSION).empty());
  REQUIRE(package_table_column_text(item, PackageColumnKind::UPDATE_RELEASE).empty());
}

TEST_CASE("Package table Release column shows package release")
{
  reset_backend_globals();

  PackageRow update = make_table_test_row("demo-1.2.4-1.fc44.x86_64", "demo", "1.2.4", "1.fc44", "x86_64");

  PackageItem item = make_table_test_item(update);

  REQUIRE(package_table_column_text(item, PackageColumnKind::RELEASE) == "1.fc44");
}

// Do not substitute another installed version's metadata for an exact installed row.
TEST_CASE("Package table exact installed row displays its own version")
{
  reset_backend_globals();

  PackageRow older = make_table_test_row("demo-1.0-1.fc44.x86_64", "demo", "1.0", "1.fc44", "x86_64");
  older.repo = "@System";
  PackageRow newer = make_table_test_row("demo-2.0-1.fc44.x86_64", "demo", "2.0", "1.fc44", "x86_64");
  newer.repo = "@System";

  dnf_backend_testonly_replace_installed_snapshot_rows({ older, newer });

  PackageItem item = make_table_test_item(older);

  REQUIRE(package_table_column_text(item, PackageColumnKind::VERSION) == older.version);
  REQUIRE(package_table_column_text(item, PackageColumnKind::RELEASE) == older.release);
  REQUIRE(package_table_column_text(item, PackageColumnKind::REPO) == older.repo);
}

// Keep the installed version and release separate from those of the update candidate.
TEST_CASE("Package table release columns handle installed rows with update candidates")
{
  reset_backend_globals();

  PackageRow installed = make_table_test_row("demo-1.2.3-4.fc44.x86_64", "demo", "1.2.3", "4.fc44", "x86_64");
  installed.repo_candidate_relation = PackageRepoCandidateRelation::NEWER;
  installed.set_repo_candidate({
      .nevra = "demo-1.2.4-1.fc44.x86_64",
      .version = "1.2.4",
      .release = "1.fc44",
      .repo = "updates",
      .is_newest_available = true,
  });

  dnf_backend_testonly_replace_installed_snapshot_rows({ installed });

  PackageItem item = make_table_test_item(installed);

  REQUIRE(package_table_column_text(item, PackageColumnKind::VERSION) == "1.2.3");
  REQUIRE(package_table_column_text(item, PackageColumnKind::UPDATE_VERSION) == "1.2.4");
  REQUIRE(package_table_column_text(item, PackageColumnKind::RELEASE) == "4.fc44");
  REQUIRE(package_table_column_text(item, PackageColumnKind::UPDATE_RELEASE) == "1.fc44");
}

// An installed row with an update shows the candidate repository rather than its installed repository.
TEST_CASE("Package table Repo column uses candidate repo for installed update rows")
{
  reset_backend_globals();

  PackageRow installed = make_table_test_row("demo-1.2.3-4.fc44.x86_64", "demo", "1.2.3", "4.fc44", "x86_64");
  installed.repo = "@System";
  installed.repo_candidate_relation = PackageRepoCandidateRelation::NEWER;
  installed.set_repo_candidate({
      .nevra = "demo-1.2.4-1.fc44.x86_64",
      .version = "1.2.4",
      .release = "1.fc44",
      .repo = "updates",
      .is_newest_available = true,
  });

  dnf_backend_testonly_replace_installed_snapshot_rows({ installed });

  PackageItem item = make_table_test_item(installed);

  REQUIRE(package_table_column_text(item, PackageColumnKind::REPO) == "updates");
}

TEST_CASE("Package table Update Release column uses candidate release for update rows")
{
  reset_backend_globals();

  PackageRow installed = make_table_test_row("demo-1.2.3-4.fc44.x86_64", "demo", "1.2.3", "4.fc44", "x86_64");
  PackageRow update = make_table_test_row("demo-1.2.4-1.fc44.x86_64", "demo", "1.2.4", "1.fc44", "x86_64");
  update.is_newest_available = true;

  dnf_backend_testonly_replace_installed_snapshot_rows({ installed });

  PackageItem item = make_table_test_item(update);

  REQUIRE(package_table_column_text(item, PackageColumnKind::UPDATE_RELEASE) == "1.fc44");
}

TEST_CASE("Package table Repo column uses candidate repo for update rows")
{
  reset_backend_globals();

  PackageRow installed = make_table_test_row("demo-1.2.3-4.fc44.x86_64", "demo", "1.2.3", "4.fc44", "x86_64");
  installed.repo = "@System";

  PackageRow update = make_table_test_row("demo-1.2.4-1.fc44.x86_64", "demo", "1.2.4", "1.fc44", "x86_64");
  update.repo = "updates";
  update.is_newest_available = true;

  dnf_backend_testonly_replace_installed_snapshot_rows({ installed });

  PackageItem item = make_table_test_item(update);

  REQUIRE(package_table_column_text(item, PackageColumnKind::REPO) == "updates");
}

// IMPORTANT: Use the daemon target for update values and repository, even when local metadata disagrees.
// Leave the installed version and release empty if no installed row is known.
TEST_CASE("Package table update columns use daemon upgrade target")
{
  reset_backend_globals();

  PackageItem item {};
  item.row = make_table_test_row("demo-1.2.4-1.fc44.x86_64", "demo", "1.2.4", "1.fc44", "x86_64");
  item.row.repo = "metadata-repo";

  DaemonUpgradeTarget target;
  target.name = "demo";
  target.arch = "x86_64";
  target.version = "1.2.5";
  target.release = "2.fc44";
  target.nevra = "demo-1.2.5-2.fc44.x86_64";
  target.full_nevra = target.nevra;
  target.repo_id = "daemon-repo";

  item.daemon_upgrade = std::make_shared<DaemonUpgradeRowContext>(DaemonUpgradeRowContext {
      .target = target,
  });
  InstalledPackageResolution resolution = dnf_backend_resolve_installed_package(item.row);
  package_table_fill_item_display_values(item, resolution, true);

  REQUIRE(package_table_column_text(item, PackageColumnKind::VERSION).empty());
  REQUIRE(package_table_column_text(item, PackageColumnKind::UPDATE_VERSION) == "1.2.5");
  REQUIRE(package_table_column_text(item, PackageColumnKind::RELEASE).empty());
  REQUIRE(package_table_column_text(item, PackageColumnKind::UPDATE_RELEASE) == "2.fc44");
  REQUIRE(package_table_column_text(item, PackageColumnKind::REPO) == "daemon-repo");
}

// Installed metadata supplies the current version and release, not the daemon target.
TEST_CASE("Package table daemon upgrade rows use installed version when available")
{
  reset_backend_globals();

  PackageRow installed = make_table_test_row("demo-1.2.4-1.fc44.x86_64", "demo", "1.2.4", "1.fc44", "x86_64");
  installed.repo = "@System";
  dnf_backend_testonly_replace_installed_snapshot_rows({ installed });

  PackageItem item {};
  item.row = make_table_test_row("demo-1.2.5-2.fc44.x86_64", "demo", "1.2.5", "2.fc44", "x86_64");

  DaemonUpgradeTarget target;
  target.name = "demo";
  target.arch = "x86_64";
  target.version = "1.2.5";
  target.release = "2.fc44";
  target.nevra = "demo-1.2.5-2.fc44.x86_64";
  target.full_nevra = target.nevra;
  target.repo_id = "daemon-repo";

  item.daemon_upgrade = std::make_shared<DaemonUpgradeRowContext>(DaemonUpgradeRowContext {
      .target = target,
  });
  InstalledPackageResolution resolution = dnf_backend_resolve_installed_package(item.row);
  package_table_fill_item_display_values(item, resolution, true);

  REQUIRE(package_table_column_text(item, PackageColumnKind::VERSION) == "1.2.4");
  REQUIRE(package_table_column_text(item, PackageColumnKind::UPDATE_VERSION) == "1.2.5");
  REQUIRE(package_table_column_text(item, PackageColumnKind::RELEASE) == "1.fc44");
  REQUIRE(package_table_column_text(item, PackageColumnKind::UPDATE_RELEASE) == "2.fc44");
}

TEST_CASE("Package table Version sorter uses stored item values")
{
  reset_backend_globals();

  PackageTableTestState state;
  PackageRow left = make_table_test_row("left-1.0-1.x86_64", "left", "1.0", "1", "x86_64");
  PackageRow right = make_table_test_row("right-2.0-1.x86_64", "right", "2.0", "1", "x86_64");

  REQUIRE(compare_table_test_rows(state, left, right, PackageColumnKind::VERSION) < 0);
}

// RPM ordering places 1.2.9 before 1.2.10, unlike plain text ordering.
TEST_CASE("Package table Version sorter uses RPM version order")
{
  reset_backend_globals();

  PackageTableTestState state;
  PackageRow left = make_table_test_row("left-1.2.9-1.x86_64", "left", "1.2.9", "1", "x86_64");
  PackageRow right = make_table_test_row("right-1.2.10-1.x86_64", "right", "1.2.10", "1", "x86_64");
  left.is_newest_available = true;
  right.is_newest_available = true;

  REQUIRE(compare_table_test_rows(state, left, right, PackageColumnKind::VERSION) < 0);
}

// Epoch takes precedence over the displayed version when sorting.
TEST_CASE("Package table Version sorter uses RPM epoch order")
{
  reset_backend_globals();

  PackageTableTestState state;
  PackageRow left = make_table_test_row("left-99.0-1.x86_64", "left", "99.0", "1", "x86_64", "0");
  PackageRow right = make_table_test_row("right-1.0-1.x86_64", "right", "1.0", "1", "x86_64", "1");

  REQUIRE(compare_table_test_rows(state, left, right, PackageColumnKind::VERSION) < 0);
}

// RPM sorts a tilde pre-release before the corresponding final version.
TEST_CASE("Package table Version sorter handles RPM pre-release marker")
{
  reset_backend_globals();

  PackageTableTestState state;
  PackageRow left = make_table_test_row("left-1.0~rc1-1.x86_64", "left", "1.0~rc1", "1", "x86_64");
  PackageRow right = make_table_test_row("right-1.0-1.x86_64", "right", "1.0", "1", "x86_64");

  REQUIRE(compare_table_test_rows(state, left, right, PackageColumnKind::VERSION) < 0);
}

// Equal epoch and version values fall back to package name, not release.
TEST_CASE("Package table Version sorter ignores Release")
{
  reset_backend_globals();

  PackageTableTestState state;
  PackageRow left = make_table_test_row("bravo-1.0-2.x86_64", "bravo", "1.0", "2", "x86_64");
  PackageRow right = make_table_test_row("alpha-1.0-10.x86_64", "alpha", "1.0", "10", "x86_64");
  left.is_newest_available = true;
  right.is_newest_available = true;

  REQUIRE(compare_table_test_rows(state, left, right, PackageColumnKind::VERSION) > 0);
}

TEST_CASE("Package table Update Version sorter uses stored item values")
{
  reset_backend_globals();

  PackageTableTestState state;
  PackageRow installed_left = make_table_test_row("left-1.0-1.x86_64", "left", "1.0", "1", "x86_64");
  PackageRow installed_right = make_table_test_row("right-1.0-1.x86_64", "right", "1.0", "1", "x86_64");
  dnf_backend_testonly_replace_installed_snapshot_rows({ installed_left, installed_right });

  PackageRow left = make_table_test_row("left-1.2.9-1.x86_64", "left", "1.2.9", "1", "x86_64");
  PackageRow right = make_table_test_row("right-1.2.10-1.x86_64", "right", "1.2.10", "1", "x86_64");

  REQUIRE(compare_table_test_rows(state, left, right, PackageColumnKind::UPDATE_VERSION) < 0);
}

// Equal update epoch and version values fall back to package name, not update release.
TEST_CASE("Package table Update Version sorter ignores Update Release")
{
  reset_backend_globals();

  PackageTableTestState state;
  PackageRow installed_left = make_table_test_row("bravo-0.9-1.x86_64", "bravo", "0.9", "1", "x86_64");
  PackageRow installed_right = make_table_test_row("alpha-0.9-1.x86_64", "alpha", "0.9", "1", "x86_64");
  dnf_backend_testonly_replace_installed_snapshot_rows({ installed_left, installed_right });

  PackageRow left = make_table_test_row("bravo-1.0-2.x86_64", "bravo", "1.0", "2", "x86_64");
  PackageRow right = make_table_test_row("alpha-1.0-10.x86_64", "alpha", "1.0", "10", "x86_64");

  REQUIRE(compare_table_test_rows(state, left, right, PackageColumnKind::UPDATE_VERSION) > 0);
}

TEST_CASE("Package table Update Version sorter uses candidate epoch")
{
  reset_backend_globals();

  PackageTableTestState state;
  PackageRow left = make_table_test_row("left-1.0-1.x86_64", "left", "1.0", "1", "x86_64");
  left.repo_candidate_relation = PackageRepoCandidateRelation::NEWER;
  left.set_repo_candidate({ .epoch = "0", .version = "99.0", .release = "1", .is_newest_available = true });

  PackageRow right = make_table_test_row("right-1.0-1.x86_64", "right", "1.0", "1", "x86_64");
  right.repo_candidate_relation = PackageRepoCandidateRelation::NEWER;
  right.set_repo_candidate({ .epoch = "1", .version = "1.0", .release = "1", .is_newest_available = true });

  dnf_backend_testonly_replace_installed_snapshot_rows({ left, right });

  REQUIRE(compare_table_test_rows(state, left, right, PackageColumnKind::UPDATE_VERSION) < 0);
}

TEST_CASE("Package table Update Version sorter uses daemon target epoch")
{
  reset_backend_globals();

  PackageTableTestState state;
  PackageTableRow left {
    .row = make_table_test_row("left-99.0-1.x86_64", "left", "99.0", "1", "x86_64", "0"),
    .daemon_upgrade = {},
  };
  DaemonUpgradeTarget left_target;
  left_target.name = "left";
  left_target.arch = "x86_64";
  left_target.epoch = "0";
  left_target.version = "99.0";
  left_target.release = "1";
  left_target.nevra = "left-99.0-1.x86_64";
  left.daemon_upgrade = std::make_shared<DaemonUpgradeRowContext>(DaemonUpgradeRowContext {
      .target = left_target,
  });

  PackageTableRow right {
    .row = make_table_test_row("right-1.0-1.x86_64", "right", "1.0", "1", "x86_64", "1"),
    .daemon_upgrade = {},
  };
  DaemonUpgradeTarget right_target;
  right_target.name = "right";
  right_target.arch = "x86_64";
  right_target.epoch = "1";
  right_target.version = "1.0";
  right_target.release = "1";
  right_target.nevra = "right-1.0-1.x86_64";
  right.daemon_upgrade = std::make_shared<DaemonUpgradeRowContext>(DaemonUpgradeRowContext {
      .target = right_target,
  });

  GObject *left_object = make_package_object(state.context, left);
  GObject *right_object = make_package_object(state.context, right);
  int result = package_table_column_sorter_compare(
      left_object, right_object, GINT_TO_POINTER(static_cast<int>(PackageColumnKind::UPDATE_VERSION) + 1));
  g_object_unref(left_object);
  g_object_unref(right_object);

  REQUIRE(result < 0);
}

TEST_CASE("Package table Update Version sorter keeps absent values first")
{
  reset_backend_globals();

  PackageTableTestState state;
  PackageRow left = make_table_test_row("left-1.0-1.x86_64", "left", "1.0", "1", "x86_64");
  PackageRow installed_right = make_table_test_row("right-1.0-1.x86_64", "right", "1.0", "1", "x86_64");
  dnf_backend_testonly_replace_installed_snapshot_rows({ installed_right });
  PackageRow right = make_table_test_row("right-2.0-1.x86_64", "right", "2.0", "1", "x86_64");
  right.is_newest_available = true;

  REQUIRE(compare_table_test_rows(state, left, right, PackageColumnKind::UPDATE_VERSION) < 0);
}

// Release uses RPM ordering too, so 2.fc44 sorts before 10.fc44.
TEST_CASE("Package table Release sorter uses RPM version order")
{
  reset_backend_globals();

  PackageTableTestState state;
  PackageRow left = make_table_test_row("left-1.0-2.fc44.x86_64", "left", "1.0", "2.fc44", "x86_64");
  PackageRow right = make_table_test_row("right-1.0-10.fc44.x86_64", "right", "1.0", "10.fc44", "x86_64");
  left.is_newest_available = true;
  right.is_newest_available = true;

  REQUIRE(compare_table_test_rows(state, left, right, PackageColumnKind::RELEASE) < 0);
}

TEST_CASE("Package table Release sorter handles RPM pre-release marker")
{
  reset_backend_globals();

  PackageTableTestState state;
  PackageRow left = make_table_test_row("left-1.0-1~beta.x86_64", "left", "1.0", "1~beta", "x86_64");
  PackageRow right = make_table_test_row("right-1.0-1.x86_64", "right", "1.0", "1", "x86_64");

  REQUIRE(compare_table_test_rows(state, left, right, PackageColumnKind::RELEASE) < 0);
}

TEST_CASE("Package table Release sorter ignores Version and epoch")
{
  reset_backend_globals();

  PackageTableTestState state;
  PackageRow left = make_table_test_row("left-2.0-1.x86_64", "left", "2.0", "1", "x86_64", "1");
  PackageRow right = make_table_test_row("right-1.0-10.x86_64", "right", "1.0", "10", "x86_64", "0");

  REQUIRE(compare_table_test_rows(state, left, right, PackageColumnKind::RELEASE) < 0);
}

TEST_CASE("Package table Update Release sorter uses RPM version order")
{
  reset_backend_globals();

  PackageTableTestState state;
  PackageRow installed_left = make_table_test_row("left-1.0-1.x86_64", "left", "1.0", "1", "x86_64");
  PackageRow installed_right = make_table_test_row("right-1.0-1.x86_64", "right", "1.0", "1", "x86_64");
  dnf_backend_testonly_replace_installed_snapshot_rows({ installed_left, installed_right });

  PackageRow left = make_table_test_row("left-1.0-2.fc44.x86_64", "left", "1.0", "2.fc44", "x86_64");
  PackageRow right = make_table_test_row("right-1.0-10.fc44.x86_64", "right", "1.0", "10.fc44", "x86_64");

  REQUIRE(compare_table_test_rows(state, left, right, PackageColumnKind::UPDATE_RELEASE) < 0);
}

TEST_CASE("Package table Update Release sorter ignores Update Version")
{
  reset_backend_globals();

  PackageTableTestState state;
  PackageRow installed_left = make_table_test_row("left-0.9-1.x86_64", "left", "0.9", "1", "x86_64");
  PackageRow installed_right = make_table_test_row("right-0.9-1.x86_64", "right", "0.9", "1", "x86_64");
  dnf_backend_testonly_replace_installed_snapshot_rows({ installed_left, installed_right });

  PackageRow left = make_table_test_row("left-2.0-1.x86_64", "left", "2.0", "1", "x86_64");
  PackageRow right = make_table_test_row("right-1.0-10.x86_64", "right", "1.0", "10", "x86_64");
  left.is_newest_available = true;
  right.is_newest_available = true;

  REQUIRE(compare_table_test_rows(state, left, right, PackageColumnKind::UPDATE_RELEASE) < 0);
}

TEST_CASE("Package table Repo sorter uses stored item values")
{
  reset_backend_globals();

  PackageTableTestState state;
  PackageRow left = make_table_test_row("left-1.0-1.x86_64", "left", "1.0", "1", "x86_64");
  left.repo = "fedora";
  PackageRow right = make_table_test_row("right-1.0-1.x86_64", "right", "1.0", "1", "x86_64");
  right.repo = "updates";

  REQUIRE(compare_table_test_rows(state, left, right, PackageColumnKind::REPO) < 0);
}

// Sort by the displayed candidate repository rather than the installed repository.
TEST_CASE("Package table Repo sorter uses the candidate repository")
{
  reset_backend_globals();

  PackageTableTestState state;
  PackageRow left = make_table_test_row("left-1.0-1.x86_64", "left", "1.0", "1", "x86_64");
  left.repo = "@System";
  left.repo_candidate_relation = PackageRepoCandidateRelation::NEWER;
  left.set_repo_candidate({
      .nevra = "left-2.0-1.x86_64",
      .version = "2.0",
      .release = "1",
      .repo = "updates",
      .is_newest_available = true,
  });
  PackageRow right = make_table_test_row("right-1.0-1.x86_64", "right", "1.0", "1", "x86_64");
  right.repo = "fedora";

  dnf_backend_testonly_replace_installed_snapshot_rows({ left });

  REQUIRE(package_table_column_text(make_table_test_item(left), PackageColumnKind::REPO) == "updates");
  REQUIRE(compare_table_test_rows(state, left, right, PackageColumnKind::REPO) > 0);
  REQUIRE(compare_table_test_rows(state, right, left, PackageColumnKind::REPO) < 0);
}

TEST_CASE("Package table sorter falls back to name and NEVRA")
{
  reset_backend_globals();

  PackageTableTestState state;
  PackageRow left = make_table_test_row("demo-1.0-1.x86_64", "demo", "1.0", "1", "x86_64");
  PackageRow right = make_table_test_row("other-1.0-1.x86_64", "other", "1.0", "1", "x86_64");

  REQUIRE(compare_table_test_rows(state, left, right, PackageColumnKind::VERSION) < 0);

  right.name = left.name;
  right.nevra = "demo-1.0-2.x86_64";
  REQUIRE(compare_table_test_rows(state, left, right, PackageColumnKind::VERSION) < 0);
}

// RPM considers 1.02 and 1.2 equal. Use package name to break the tie.
TEST_CASE("Package table sorter falls back after RPM-equal Version values")
{
  reset_backend_globals();

  PackageTableTestState state;
  PackageRow left = make_table_test_row("zulu-1.02-1.x86_64", "zulu", "1.02", "1", "x86_64");
  PackageRow right = make_table_test_row("alpha-1.2-1.x86_64", "alpha", "1.2", "1", "x86_64");

  REQUIRE(compare_table_test_rows(state, left, right, PackageColumnKind::VERSION) > 0);
}

// Another installed version of the same package must not supply this row's sort values.
TEST_CASE("Package table sorter uses exact installed row EVR")
{
  reset_backend_globals();

  PackageTableTestState state;
  PackageRow older = make_table_test_row("demo-99.0-1.x86_64", "demo", "99.0", "1", "x86_64", "0");
  older.repo = "@System";
  PackageRow newer = make_table_test_row("demo-1.0-1.x86_64", "demo", "1.0", "1", "x86_64", "1");
  newer.repo = "@System";
  PackageRow comparison = make_table_test_row("other-1.0-1.x86_64", "other", "1.0", "1", "x86_64", "1");

  dnf_backend_testonly_replace_installed_snapshot_rows({ older, newer });

  REQUIRE(compare_table_test_rows(state, older, comparison, PackageColumnKind::VERSION) < 0);
}

// Version and Release sorting must use the installed values shown in the compact row.
TEST_CASE("Package table compact row sorter uses the projected installed EVR")
{
  reset_backend_globals();

  PackageTableTestState state;
  state.displayed_query.kind = DisplayedPackageQueryKind::LIST_PACKAGES;
  state.displayed_query.latest_only = true;

  PackageRow installed = make_table_test_row("demo-99.0-2.x86_64", "demo", "99.0", "2", "x86_64", "0");
  dnf_backend_testonly_replace_installed_snapshot_rows({ installed });

  PackageRow update = make_table_test_row("demo-1.0-20.x86_64", "demo", "1.0", "20", "x86_64", "2");
  update.is_newest_available = true;
  PackageRow comparison = make_table_test_row("other-1.0-10.x86_64", "other", "1.0", "10", "x86_64", "1");

  REQUIRE(compare_table_test_rows(state, update, comparison, PackageColumnKind::VERSION) < 0);
  REQUIRE(compare_table_test_rows(state, update, comparison, PackageColumnKind::RELEASE) < 0);
}

TEST_CASE("Package table daemon row sorter keeps absent installed EVRs first")
{
  reset_backend_globals();
  PackageTableTestState state;
  PackageTableRow daemon_row {
    .row = make_table_test_row("zulu-2.0-2.x86_64", "zulu", "2.0", "2", "x86_64", "1"),
    .daemon_upgrade = std::make_shared<DaemonUpgradeRowContext>(),
  };
  PackageRow ordinary = make_table_test_row("alpha-1.0-1.x86_64", "alpha", "1.0", "1", "x86_64");

  GObject *daemon_object = make_package_object(state.context, daemon_row);
  GObject *ordinary_object = make_package_object(state.context, ordinary);
  int version_result = package_table_column_sorter_compare(
      daemon_object, ordinary_object, GINT_TO_POINTER(static_cast<int>(PackageColumnKind::VERSION) + 1));
  int release_result = package_table_column_sorter_compare(
      daemon_object, ordinary_object, GINT_TO_POINTER(static_cast<int>(PackageColumnKind::RELEASE) + 1));
  g_object_unref(daemon_object);
  g_object_unref(ordinary_object);

  REQUIRE(version_result < 0);
  REQUIRE(release_result < 0);
}

// IMPORTANT: Comparisons must use the values stored on each item, even after the installed snapshot changes.
TEST_CASE("Package table sorter keeps existing item values after installed snapshot changes")
{
  reset_backend_globals();

  PackageTableTestState state;
  state.displayed_query.kind = DisplayedPackageQueryKind::LIST_PACKAGES;
  state.displayed_query.latest_only = true;

  PackageRow installed = make_table_test_row("demo-1.0-1.x86_64", "demo", "1.0", "1", "x86_64");
  dnf_backend_testonly_replace_installed_snapshot_rows({ installed });

  PackageRow update = make_table_test_row("demo-2.0-1.x86_64", "demo", "2.0", "1", "x86_64");
  update.is_newest_available = true;
  PackageRow comparison = make_table_test_row("other-1.2-1.x86_64", "other", "1.2", "1", "x86_64");

  GObject *update_object = make_package_object(state.context, update);
  GObject *comparison_object = make_package_object(state.context, comparison);

  installed.version = "1.3";
  dnf_backend_testonly_replace_installed_snapshot_rows({ installed });

  int result = package_table_column_sorter_compare(
      update_object, comparison_object, GINT_TO_POINTER(static_cast<int>(PackageColumnKind::VERSION) + 1));

  g_object_unref(update_object);
  g_object_unref(comparison_object);

  REQUIRE(result < 0);
}
