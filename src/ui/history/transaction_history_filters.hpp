// -----------------------------------------------------------------------------
// transaction_history_filters.hpp
// Text and local-date validation for transaction history filters
// -----------------------------------------------------------------------------
#pragma once

#include <cstdint>
#include <string>

std::string history_trim_filter_text(const char *text);

// Parse local dates in YYYY-MM-DD format, including the whole end day.
// Empty bounds mean no limit. On failure, error contains the user-facing message.
bool
history_parse_date_range(const char *from_text, const char *to_text, int64_t &from, int64_t &to, std::string &error);
