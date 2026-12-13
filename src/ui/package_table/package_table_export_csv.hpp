// SPDX-License-Identifier: MIT
// Package table CSV formatting
//
// Converts already formatted package table values into CSV text.
#pragma once

#include <string>
#include <vector>

void package_table_export_csv_append_row(std::string &csv, const std::vector<std::string> &fields);
