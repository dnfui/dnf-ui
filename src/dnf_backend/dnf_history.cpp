// -----------------------------------------------------------------------------
// src/dnf_backend/dnf_history.cpp
// Read-only transaction history queries
// -----------------------------------------------------------------------------
#include "dnf_backend/dnf_backend.hpp"

#include "dnf_backend/base_manager.hpp"
#include "i18n.hpp"

#include <algorithm>
#include <iterator>
#include <limits>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <utility>

#include <libdnf5/transaction/transaction.hpp>
#include <libdnf5/transaction/transaction_history.hpp>
#include <libdnf5/transaction/transaction_item.hpp>
#include <libdnf5/transaction/transaction_item_action.hpp>

namespace {

constexpr size_t kHistoryTransactionChunkSize = 128;

void
throw_if_history_cancelled(GCancellable *cancellable)
{
  if (cancellable && g_cancellable_is_cancelled(cancellable)) {
    throw std::runtime_error(_("History load was cancelled."));
  }
}

TransactionHistoryAction
history_action_from_libdnf(libdnf5::transaction::TransactionItemAction action)
{
  using libdnf5::transaction::TransactionItemAction;

  switch (action) {
  case TransactionItemAction::INSTALL:
    return TransactionHistoryAction::INSTALL;
  case TransactionItemAction::UPGRADE:
    return TransactionHistoryAction::UPGRADE;
  case TransactionItemAction::DOWNGRADE:
    return TransactionHistoryAction::DOWNGRADE;
  case TransactionItemAction::REINSTALL:
    return TransactionHistoryAction::REINSTALL;
  case TransactionItemAction::REMOVE:
    return TransactionHistoryAction::REMOVE;
  case TransactionItemAction::REPLACED:
    return TransactionHistoryAction::REPLACED;
  case TransactionItemAction::REASON_CHANGE:
    return TransactionHistoryAction::REASON_CHANGE;
  default:
    return TransactionHistoryAction::OTHER;
  }
}

bool
history_transaction_succeeded(libdnf5::transaction::Transaction &transaction)
{
  return transaction.get_state() == libdnf5::transaction::TransactionState::OK;
}

TransactionHistoryPackageRow
make_history_row(libdnf5::transaction::Transaction &transaction,
                 libdnf5::transaction::Package &package,
                 bool succeeded,
                 TransactionHistoryAction action,
                 const std::string &description)
{
  TransactionHistoryPackageRow row;
  row.transaction_id = transaction.get_id();
  row.started_at = transaction.get_dt_start();
  // NOTE: Historical package items can keep STARTED as their item state even when the transaction completed
  // successfully.
  row.succeeded = succeeded;
  row.action = action;
  row.package_id = package.to_string();
  row.name = package.get_name();
  row.repo = package.get_repoid();
  row.description = description;
  return row;
}

// Use Unicode case folding rather than ASCII lowercasing for history searches.
std::string
history_filter_text(const std::string &text)
{
  char *folded = g_utf8_casefold(text.c_str(), -1);
  if (!folded) {
    return text;
  }

  std::string result = folded;
  g_free(folded);
  return result;
}

// Fold filter text once so only the candidate text needs folding during the scan.
TransactionHistoryFilter
normalize_history_filter(TransactionHistoryFilter filter)
{
  filter.package_text = history_filter_text(filter.package_text);
  filter.detail_text = history_filter_text(filter.detail_text);
  return filter;
}

bool
history_transaction_matches_result(bool succeeded, TransactionHistoryResultFilter result)
{
  switch (result) {
  case TransactionHistoryResultFilter::OK:
    return succeeded;
  case TransactionHistoryResultFilter::FAILED:
    return !succeeded;
  case TransactionHistoryResultFilter::ALL:
  default:
    return true;
  }
}

bool
history_text_contains_filter(const std::string &text, const std::string &filter_text)
{
  return history_filter_text(text).find(filter_text) != std::string::npos;
}

bool
history_package_matches_name_filter(const std::string &name, const TransactionHistoryFilter &filter)
{
  if (filter.package_text.empty()) {
    return true;
  }

  if (filter.exact_match) {
    return history_filter_text(name) == filter.package_text;
  }

  return history_text_contains_filter(name, filter.package_text);
}

// Use a case-insensitive glob to narrow the libdnf5 query for ASCII search terms.
// Unicode searches require the full scan to preserve case-folded matches.
std::optional<std::string>
history_package_name_glob(const TransactionHistoryFilter &filter)
{
  if (filter.package_text.empty()) {
    return std::nullopt;
  }

  for (unsigned char character : filter.package_text) {
    if (character >= 128) {
      return std::nullopt;
    }
  }

  std::string normalized_text = history_filter_text(filter.package_text);
  std::string pattern;
  if (!filter.exact_match) {
    pattern = "*";
  }

  // Treat glob metacharacters in the search term as literal text.
  for (unsigned char character : normalized_text) {
    if (character >= 'a' && character <= 'z') {
      pattern += '[';
      pattern += static_cast<char>(character);
      pattern += static_cast<char>(character - 'a' + 'A');
      pattern += ']';
    } else if (character == '*') {
      pattern += "[*]";
    } else if (character == '?') {
      pattern += "[?]";
    } else if (character == '[') {
      pattern += "[[]";
    } else if (character == ']') {
      pattern += "[]]";
    } else {
      pattern += static_cast<char>(character);
    }
  }

  if (!filter.exact_match) {
    pattern += '*';
  }
  return pattern;
}

// The caller checks transaction-level filters before inspecting individual packages.
bool
history_package_matches_filter(libdnf5::transaction::Package &package,
                               const TransactionHistoryFilter &filter,
                               TransactionHistoryAction action,
                               const std::string &description)
{
  if (filter.action_filter_enabled && filter.actions.count(action) == 0) {
    return false;
  }

  if (!history_package_matches_name_filter(package.get_name(), filter)) {
    return false;
  }

  if (!filter.detail_text.empty()) {
    if (!history_text_contains_filter(package.get_repoid(), filter.detail_text) &&
        !history_text_contains_filter(description, filter.detail_text) &&
        !history_text_contains_filter(package.get_arch(), filter.detail_text)) {
      return false;
    }
  }

  return true;
}

// Sort by transaction ID rather than timestamp to keep the order consistent when system time changes.
void
sort_history_transactions_newest_first(std::vector<libdnf5::transaction::Transaction> &transactions)
{
  std::sort(transactions.begin(), transactions.end(), [](const auto &left, const auto &right) {
    return left.get_id() > right.get_id();
  });
}

// The caller scans one row beyond the requested page, unless history is exhausted.
TransactionHistoryPage
history_page_from_rows(const std::vector<TransactionHistoryPackageRow> &rows,
                       bool scan_complete,
                       TransactionHistoryCursor cursor,
                       size_t max_package_rows)
{
  TransactionHistoryPage page;
  page.next_cursor.row_offset = cursor.row_offset;
  if (max_package_rows == 0 || cursor.row_offset >= rows.size()) {
    page.has_more = !scan_complete && max_package_rows > 0;
    return page;
  }

  size_t available_rows = rows.size() - cursor.row_offset;
  size_t page_size = std::min(max_package_rows, available_rows);
  auto page_begin =
      rows.begin() + static_cast<std::vector<TransactionHistoryPackageRow>::difference_type>(cursor.row_offset);
  auto page_end = page_begin + static_cast<std::vector<TransactionHistoryPackageRow>::difference_type>(page_size);
  page.rows.assign(page_begin, page_end);
  page.next_cursor.row_offset = cursor.row_offset + page.rows.size();
  page.has_more = page.next_cursor.row_offset < rows.size() || !scan_complete;
  return page;
}

}

// Retain the private Base, scan position and matching rows across pages of one applied filter.
// IMPORTANT: Only backend workers access libdnf5 objects. Returned rows are plain values.
class TransactionHistoryQuery {
  public:
  TransactionHistoryQuery(std::shared_ptr<libdnf5::Base> query_base,
                          TransactionHistoryFilter query_filter,
                          std::vector<int64_t> ids)
      : base(std::move(query_base))
      , filter(std::move(query_filter))
      , transaction_ids(std::move(ids))
  {
  }

  TransactionHistoryPage page(TransactionHistoryCursor cursor, size_t max_package_rows, GCancellable *cancellable)
  {
    // A cancelled page request may still be running when another request reuses this query.
    std::lock_guard<std::mutex> lock(mutex);
    throw_if_history_cancelled(cancellable);
    if (max_package_rows == 0) {
      return history_page_from_rows(rows, scan_complete, cursor, max_package_rows);
    }

    // Look one row ahead to determine whether another page exists without scanning all history.
    size_t required_rows = cursor.row_offset;
    size_t remaining = std::numeric_limits<size_t>::max() - required_rows;
    size_t requested_rows = max_package_rows < remaining ? max_package_rows + 1 : remaining;
    required_rows += requested_rows;
    scan_until(required_rows, cancellable);
    return history_page_from_rows(rows, scan_complete, cursor, max_package_rows);
  }

  private:
  void load_next_transaction_chunk(GCancellable *cancellable)
  {
    throw_if_history_cancelled(cancellable);
    if (transaction_offset >= transaction_ids.size()) {
      scan_complete = true;
      return;
    }

    // Read transaction IDs from the end of the list to visit the newest transactions first.
    const size_t chunk_end = transaction_ids.size() - transaction_offset;
    loaded_chunk_size = std::min(kHistoryTransactionChunkSize, chunk_end);
    const size_t chunk_begin = chunk_end - loaded_chunk_size;
    std::vector<int64_t> chunk_ids(
        transaction_ids.begin() + static_cast<std::vector<int64_t>::difference_type>(chunk_begin),
        transaction_ids.begin() + static_cast<std::vector<int64_t>::difference_type>(chunk_end));

    auto history = base->get_transaction_history();
    auto loaded_transactions = history->list_transactions(chunk_ids);
    throw_if_history_cancelled(cancellable);
    sort_history_transactions_newest_first(loaded_transactions);
    transactions = std::move(loaded_transactions);
    transaction_index = 0;
  }

  void finish_transaction_chunk()
  {
    transaction_offset += loaded_chunk_size;
    loaded_chunk_size = 0;
    transactions.clear();
    transaction_index = 0;
    if (transaction_offset >= transaction_ids.size()) {
      scan_complete = true;
    }
  }

  void scan_transaction(libdnf5::transaction::Transaction &transaction, GCancellable *cancellable)
  {
    const bool succeeded = history_transaction_succeeded(transaction);
    if (!history_transaction_matches_result(succeeded, filter.result)) {
      return;
    }

    const int64_t started_at = transaction.get_dt_start();
    if (started_at < filter.from || started_at > filter.to) {
      return;
    }

    // Defer reading the description unless a detail filter or matching package needs it.
    bool description_loaded = !filter.detail_text.empty();
    std::string description = description_loaded ? transaction.get_description() : "";
    // IMPORTANT: Collect rows separately so cancellation cannot leave a partly scanned transaction in the retained
    // rows.
    std::vector<TransactionHistoryPackageRow> transaction_rows;
    auto packages = transaction.get_packages();
    for (auto &package : packages) {
      throw_if_history_cancelled(cancellable);

      const TransactionHistoryAction action = history_action_from_libdnf(package.get_action());
      if (!history_package_matches_filter(package, filter, action, description)) {
        continue;
      }

      if (!description_loaded) {
        description = transaction.get_description();
        description_loaded = true;
      }
      transaction_rows.push_back(make_history_row(transaction, package, succeeded, action, description));
    }

    rows.insert(
        rows.end(), std::make_move_iterator(transaction_rows.begin()), std::make_move_iterator(transaction_rows.end()));
  }

  void scan_until(size_t required_rows, GCancellable *cancellable)
  {
    while (!scan_complete && rows.size() < required_rows) {
      throw_if_history_cancelled(cancellable);

      if (transactions.empty()) {
        load_next_transaction_chunk(cancellable);
        if (transactions.empty()) {
          finish_transaction_chunk();
          continue;
        }
      }

      scan_transaction(transactions[transaction_index], cancellable);
      ++transaction_index;
      if (transaction_index >= transactions.size()) {
        finish_transaction_chunk();
      }
    }
  }

  std::shared_ptr<libdnf5::Base> base;
  TransactionHistoryFilter filter;
  std::vector<int64_t> transaction_ids;
  std::vector<libdnf5::transaction::Transaction> transactions;
  std::vector<TransactionHistoryPackageRow> rows;
  size_t transaction_offset = 0;
  size_t loaded_chunk_size = 0;
  size_t transaction_index = 0;
  bool scan_complete = false;
  std::mutex mutex;
};

#ifdef DNFUI_BUILD_TESTS
bool
dnf_backend_history_text_matches_filter_for_tests(const std::string &text, const std::string &filter_text)
{
  return history_text_contains_filter(text, history_filter_text(filter_text));
}

bool
dnf_backend_history_package_matches_filter_for_tests(const std::string &name, const TransactionHistoryFilter &filter)
{
  return history_package_matches_name_filter(name, normalize_history_filter(filter));
}

std::optional<std::string>
dnf_backend_history_package_name_glob_for_tests(const TransactionHistoryFilter &filter)
{
  return history_package_name_glob(filter);
}

TransactionHistoryPage
dnf_backend_transaction_history_page_for_tests(const std::vector<TransactionHistoryPackageRow> &rows,
                                               bool scan_complete,
                                               TransactionHistoryCursor cursor,
                                               size_t max_package_rows)
{
  return history_page_from_rows(rows, scan_complete, cursor, max_package_rows);
}
#endif

std::string
dnf_backend_transaction_history_action_to_string(TransactionHistoryAction action)
{
  switch (action) {
  case TransactionHistoryAction::INSTALL:
    return _("Install");
  case TransactionHistoryAction::UPGRADE:
    return _("Upgrade");
  case TransactionHistoryAction::DOWNGRADE:
    return _("Downgrade");
  case TransactionHistoryAction::REINSTALL:
    return _("Reinstall");
  case TransactionHistoryAction::REMOVE:
    return _("Remove");
  case TransactionHistoryAction::REPLACED:
    return _("Replaced");
  case TransactionHistoryAction::REASON_CHANGE:
    return _("Reason changed");
  case TransactionHistoryAction::OTHER:
  default:
    return _("Other");
  }
}

std::shared_ptr<TransactionHistoryQuery>
dnf_backend_create_transaction_history_query(const TransactionHistoryFilter &filter, GCancellable *cancellable)
{
  throw_if_history_cancelled(cancellable);

  auto base = BaseManager::instance().build_transaction_history_base();
  auto history = base->get_transaction_history();
  TransactionHistoryFilter normalized_filter = normalize_history_filter(filter);
  std::vector<int64_t> transaction_ids = history->list_transaction_ids();
  throw_if_history_cancelled(cancellable);

  std::optional<std::string> pattern = history_package_name_glob(filter);
  if (pattern && !transaction_ids.empty()) {
    std::vector<libdnf5::transaction::Transaction> transactions = history->list_transactions(transaction_ids);
    throw_if_history_cancelled(cancellable);
    // Include Unicode names because they may fold to ASCII. Check actual matches during the row scan.
    history->filter_transactions_by_pkg_names(transactions, { *pattern, "*[^ -~]*" });
    throw_if_history_cancelled(cancellable);

    transaction_ids.clear();
    transaction_ids.reserve(transactions.size());
    for (const auto &transaction : transactions) {
      transaction_ids.push_back(transaction.get_id());
    }
    std::sort(transaction_ids.begin(), transaction_ids.end());
  }

  return std::make_shared<TransactionHistoryQuery>(
      std::move(base), std::move(normalized_filter), std::move(transaction_ids));
}

TransactionHistoryPage
dnf_backend_list_transaction_history_page(const std::shared_ptr<TransactionHistoryQuery> &query,
                                          TransactionHistoryCursor cursor,
                                          size_t max_package_rows,
                                          GCancellable *cancellable)
{
  if (!query) {
    throw std::invalid_argument("Transaction history query is null.");
  }
  return query->page(cursor, max_package_rows, cancellable);
}
