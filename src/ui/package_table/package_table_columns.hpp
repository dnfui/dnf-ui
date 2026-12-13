// -----------------------------------------------------------------------------
// package_table_columns.hpp
// Package table column metadata and saved visibility settings.
// These declarations are shared only by the package table and menu code.
// -----------------------------------------------------------------------------
#pragma once

#include <set>
#include <string>
#include <vector>

enum class PackageColumnKind {
  STATUS,
  PACKAGE,
  VERSION,
  UPDATE_VERSION,
  RELEASE,
  UPDATE_RELEASE,
  ARCH,
  REPO,
  SIZE,
  SUMMARY,
};

struct PackageTableColumnDefinition {
  PackageColumnKind kind;
  // IMPORTANT: Saved in the user configuration. Keep existing ids unchanged when renaming column titles.
  const char *id;
  const char *title;
  int fixed_width;
  bool expand;
  bool default_visible;
};

const std::vector<PackageTableColumnDefinition> &package_table_column_definitions();

const PackageTableColumnDefinition *package_table_column_definition_by_id(const char *column_id);

// Loading old visibility settings also attempts to migrate them to the current format.
std::set<std::string> package_table_load_visible_column_ids();

bool package_table_save_visible_column_ids(const std::set<std::string> &visible);

// Reject unknown column ids and attempts to hide the last visible column, leaving the set unchanged.
bool
package_table_update_visible_column_ids(std::set<std::string> &visible_columns, const char *column_id, bool visible);

bool package_table_reset_visible_column_ids();
