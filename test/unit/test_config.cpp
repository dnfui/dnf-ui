// SPDX-License-Identifier: MIT
#include <catch2/catch_test_macros.hpp>

#include "config.hpp"
#include "ui/package_table/package_table_columns.hpp"

#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>

#include <glib.h>
#include <glib/gstdio.h>

namespace {

// Use a separate config directory so tests cannot overwrite the user's settings.
std::filesystem::path
test_config_dir()
{
  static std::filesystem::path dir = [] {
    gchar *tmp_dir = g_dir_make_tmp("dnfui-config-test-XXXXXX", nullptr);
    REQUIRE(tmp_dir != nullptr);

    std::filesystem::path path(tmp_dir);
    g_free(tmp_dir);

    REQUIRE(g_setenv("DNFUI_TEST_CONFIG_DIR", path.c_str(), TRUE));
    return path;
  }();

  return dir;
}

std::filesystem::path
test_config_file()
{
  return test_config_dir() / "dnfui.conf";
}

// Restore the directory if a failure test replaced it with a file.
void
reset_test_config_file()
{
  std::error_code error;
  if (!std::filesystem::is_directory(test_config_dir(), error)) {
    std::filesystem::remove(test_config_dir(), error);
    std::filesystem::create_directories(test_config_dir(), error);
  }
  std::filesystem::remove_all(test_config_file(), error);
  std::filesystem::remove_all(test_config_file().string() + ".tmp", error);
}

std::set<std::string>
default_visible_package_table_columns()
{
  std::set<std::string> visible;
  for (const auto &column : package_table_column_definitions()) {
    if (column.default_visible) {
      visible.insert(column.id);
    }
  }

  return visible;
}

} // namespace

TEST_CASE("Config map save and load roundtrip")
{
  reset_test_config_file();

  const std::map<std::string, std::string> saved = {
    { "paned_position", "420" },
    { "window_width", "1280" },
    { "window_height", "900" },
  };

  REQUIRE(config_save_map(saved));
  REQUIRE(std::filesystem::exists(test_config_file()));
  std::map<std::string, std::string> loaded = config_load_map();

  REQUIRE(loaded == saved);
}

// A blocked config directory must cause a failed save rather than an exception.
TEST_CASE("Config save returns false when config parent is a file")
{
  reset_test_config_file();

  std::error_code error;
  std::filesystem::remove_all(test_config_dir(), error);

  std::ofstream blocker(test_config_dir());
  REQUIRE(blocker.good());
  blocker << "not a directory\n";
  blocker.close();

  REQUIRE_FALSE(config_save_map({ { "window_width", "1280" } }));

  std::filesystem::remove(test_config_dir(), error);
  std::filesystem::create_directories(test_config_dir(), error);
  REQUIRE_FALSE(error);
}

// A failed temporary write must leave the previous saved settings intact.
TEST_CASE("Config save keeps previous file when temporary write fails")
{
  reset_test_config_file();

  REQUIRE(config_save_map({ { "window_width", "1280" } }));
  std::filesystem::path blocker = test_config_file().string() + ".tmp";
  REQUIRE(std::filesystem::create_directory(blocker));

  REQUIRE_FALSE(config_save_map({ { "window_width", "1600" } }));
  REQUIRE(std::filesystem::is_directory(blocker));
  REQUIRE_FALSE(config_save_map({ { "window_width", "1600" } }));

  std::map<std::string, std::string> loaded = config_load_map();
  REQUIRE(loaded.size() == 1);
  REQUIRE(loaded["window_width"] == "1280");
}

// Split at the first equals sign so values may contain additional equals signs.
TEST_CASE("Config loader ignores comments and malformed lines")
{
  reset_test_config_file();
  const bool config_dir_ready =
      std::filesystem::create_directories(test_config_dir()) || std::filesystem::is_directory(test_config_dir());
  REQUIRE(config_dir_ready);

  std::ofstream file(test_config_file());
  REQUIRE(file.good());
  file << "# comment\n";
  file << "missing-separator\n";
  file << "valid=value\n";
  file << "another=two=parts\n";
  file.close();

  std::map<std::string, std::string> loaded = config_load_map();

  REQUIRE(loaded.size() == 2);
  REQUIRE(loaded["valid"] == "value");
  REQUIRE(loaded["another"] == "two=parts");
}

TEST_CASE("Config paned position uses default when missing")
{
  reset_test_config_file();

  REQUIRE(config_load_paned_position() == 300);
}

TEST_CASE("Config paned position ignores invalid saved values")
{
  reset_test_config_file();
  REQUIRE(config_save_map({ { "paned_position", "123abc" } }));

  REQUIRE(config_load_paned_position() == 300);
}

TEST_CASE("Config paned position restores valid saved value")
{
  reset_test_config_file();
  REQUIRE(config_save_map({ { "paned_position", "640" } }));

  REQUIRE(config_load_paned_position() == 640);
}

TEST_CASE("Package table columns use default visibility when missing")
{
  reset_test_config_file();

  std::set<std::string> visible = package_table_load_visible_column_ids();

  const std::set<std::string> expected = { "status", "package", "version", "update-version", "arch", "summary" };
  REQUIRE(visible == expected);
  REQUIRE(config_load_map().count("package_table_hidden_columns") == 0);
}

TEST_CASE("Package table columns restore saved hidden ids")
{
  reset_test_config_file();
  REQUIRE(config_save_map({ { "package_table_hidden_columns", "summary" } }));

  std::set<std::string> visible = package_table_load_visible_column_ids();

  REQUIRE(visible.count("summary") == 0);
  REQUIRE(visible.count("package") == 1);
  REQUIRE(visible.count("release") == 1);
  REQUIRE(visible.count("update-release") == 1);
}

TEST_CASE("Package table columns ignore unknown hidden ids")
{
  reset_test_config_file();
  REQUIRE(config_save_map({ { "package_table_hidden_columns", "summary,unknown-column" } }));

  std::set<std::string> visible = package_table_load_visible_column_ids();

  REQUIRE(visible.count("summary") == 0);
  REQUIRE(visible.count("package") == 1);
  REQUIRE(visible.count("unknown-column") == 0);
}

TEST_CASE("Package table columns save visible ids as hidden settings")
{
  reset_test_config_file();

  REQUIRE(package_table_save_visible_column_ids({ "package", "version" }));

  std::set<std::string> visible = package_table_load_visible_column_ids();
  std::map<std::string, std::string> config = config_load_map();

  REQUIRE(visible == std::set<std::string>({ "package", "version" }));
  REQUIRE(config.count("package_table_hidden_columns") == 1);
  REQUIRE(config.count("package_table_columns") == 0);
}

TEST_CASE("Package table columns keep one column visible")
{
  std::set<std::string> visible = { "package" };

  REQUIRE_FALSE(package_table_update_visible_column_ids(visible, "package", false));
  REQUIRE(visible == std::set<std::string>({ "package" }));

  REQUIRE(package_table_update_visible_column_ids(visible, "version", true));
  REQUIRE(package_table_update_visible_column_ids(visible, "package", false));
  REQUIRE(visible == std::set<std::string>({ "version" }));
}

TEST_CASE("Package table columns reject unknown visibility changes")
{
  std::set<std::string> visible = { "package" };

  REQUIRE_FALSE(package_table_update_visible_column_ids(visible, "unknown-column", true));
  REQUIRE(visible == std::set<std::string>({ "package" }));
}

// Migration must preserve the visible columns and remove the obsolete config key.
TEST_CASE("Package table columns migrate old visible settings")
{
  reset_test_config_file();
  REQUIRE(config_save_map({ { "package_table_columns", "package,version,unknown-column" } }));

  std::set<std::string> visible = package_table_load_visible_column_ids();
  std::map<std::string, std::string> config = config_load_map();

  REQUIRE(visible == std::set<std::string>({ "package", "version" }));
  REQUIRE(config.count("package_table_hidden_columns") == 1);
  REQUIRE(config.count("package_table_columns") == 0);
}

TEST_CASE("Package table columns reset to defaults")
{
  reset_test_config_file();

  REQUIRE(package_table_save_visible_column_ids({ "package" }));
  REQUIRE(package_table_reset_visible_column_ids());

  REQUIRE(package_table_load_visible_column_ids() == default_visible_package_table_columns());
}

// Both a failed visibility change and a failed reset must preserve the saved settings.
TEST_CASE("Package table columns report a failed save")
{
  reset_test_config_file();

  const std::set<std::string> saved = { "package" };
  REQUIRE(package_table_save_visible_column_ids(saved));
  REQUIRE(std::filesystem::create_directory(test_config_file().string() + ".tmp"));

  SECTION("Change visible columns")
  {
    REQUIRE_FALSE(package_table_save_visible_column_ids({ "package", "version" }));
  }

  SECTION("Restore default columns")
  {
    REQUIRE_FALSE(package_table_reset_visible_column_ids());
  }

  REQUIRE(package_table_load_visible_column_ids() == saved);
}
