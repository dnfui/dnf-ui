// SPDX-License-Identifier: MIT
#include <catch2/catch_test_macros.hpp>

#include "ui/package_table/package_table_export_csv.hpp"

TEST_CASE("Package table CSV export writes headers and rows")
{
  std::string csv;
  package_table_export_csv_append_row(csv, { "Name", "Version" });
  package_table_export_csv_append_row(csv, { "bash", "5.3.9" });

  REQUIRE(csv == "Name,Version\nbash,5.3.9\n");
}

TEST_CASE("Package table CSV export escapes quoted fields")
{
  std::string csv;
  package_table_export_csv_append_row(csv, { "Name", "Summary" });
  package_table_export_csv_append_row(csv, { "demo", "Contains comma, quote \" and newline\ntext" });

  REQUIRE(csv == "Name,Summary\ndemo,\"Contains comma, quote \"\" and newline\ntext\"\n");
}

// IMPORTANT: Package metadata must not be interpreted as a spreadsheet formula when exported.
TEST_CASE("Package table CSV export protects spreadsheet formula fields")
{
  std::string csv;
  package_table_export_csv_append_row(csv, { "Summary" });
  package_table_export_csv_append_row(csv, { "=SUM(1,1)" });
  package_table_export_csv_append_row(csv, { "+cmd" });
  package_table_export_csv_append_row(csv, { "-cmd" });
  package_table_export_csv_append_row(csv, { "@formula" });

  REQUIRE(csv == "Summary\n\"'=SUM(1,1)\"\n'+cmd\n'-cmd\n'@formula\n");
}

// Leading whitespace must not bypass formula protection.
TEST_CASE("Package table CSV export protects formula fields after whitespace")
{
  std::string csv;
  package_table_export_csv_append_row(csv, { "Summary" });
  package_table_export_csv_append_row(csv, { "  =SUM(1,1)" });

  REQUIRE(csv == "Summary\n\"'  =SUM(1,1)\"\n");
}
