// -----------------------------------------------------------------------------
// src/dnf5daemon_client/transaction_service_client.hpp
// GUI client helpers for the dnf5daemon transaction path
// Declares the small client API used by the GTK frontend to prepare, apply, and release transaction requests.
// -----------------------------------------------------------------------------
#pragma once

#include "upgrade/daemon_upgrade_target.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

typedef struct _GCancellable GCancellable;

struct TransactionRequest;
struct TransactionPreview;

struct TransactionKeyImportRequest {
  std::string key_id;
  std::vector<std::string> user_ids;
  std::string fingerprint;
  std::string key_url;
};

using TransactionKeyImportCallback = std::function<bool(const TransactionKeyImportRequest &)>;

struct TransactionApplyProgress {
  bool determinate = false;
  uint64_t processed = 0;
  uint64_t total = 0;
};

using TransactionApplyProgressCallback = std::function<void(const TransactionApplyProgress &)>;

// Call on a worker thread. The key import callback runs on that worker.
// IMPORTANT: On success, the caller owns the prepared session identified by transaction_path_out and must release it.
bool transaction_service_client_preview_request(const TransactionRequest &request,
                                                TransactionPreview &preview_out,
                                                std::string &transaction_path_out,
                                                std::string &error_out,
                                                const TransactionKeyImportCallback &key_import_callback = {},
                                                GCancellable *cancellable = nullptr);
// Same threading and session ownership rules as preview_request, for Upgrade All.
bool
transaction_service_client_preview_upgrade_all_request(TransactionPreview &preview_out,
                                                       std::string &transaction_path_out,
                                                       std::string &error_out,
                                                       const TransactionKeyImportCallback &key_import_callback = {},
                                                       GCancellable *cancellable = nullptr);

// Read a snapshot of daemon upgrade targets on a worker thread, without preparing a transaction.
bool transaction_service_client_list_upgrade_targets(std::vector<DaemonUpgradeTarget> &targets_out,
                                                     std::string &error_out,
                                                     GCancellable *cancellable = nullptr);

// Refresh daemon metadata on a worker thread as part of the manual repository refresh.
bool transaction_service_client_refresh_repositories(std::string &error_out, GCancellable *cancellable = nullptr);

// Check on a worker thread whether an offline transaction is ready and scheduled for reboot.
bool transaction_service_client_has_prepared_offline_updates(bool &prepared_out,
                                                             std::string &error_out,
                                                             GCancellable *cancellable = nullptr);

// Call on a worker thread after explicit user confirmation.
// Success means no stored transaction or boot trigger remains.
bool transaction_service_client_discard_offline_transaction(std::string &error_out,
                                                            GCancellable *cancellable = nullptr);

// IMPORTANT: Apply the prepared session once, using the mode approved in its preview. The caller must release the
// session.
// Wait for the daemon reply on a worker thread, where progress and key import callbacks also run.
// transaction_started_out reports whether the daemon signalled that the live RPM transaction began.
// Offline Apply prepares changes for reboot without running the RPM transaction.
bool transaction_service_client_apply_started_request(const std::string &transaction_path,
                                                      const std::function<void(const std::string &)> &progress_callback,
                                                      const TransactionApplyProgressCallback &progress_update_callback,
                                                      const TransactionKeyImportCallback &key_import_callback,
                                                      std::string &error_out,
                                                      bool &transaction_started_out,
                                                      GCancellable *cancellable = nullptr,
                                                      bool offline = false);

// Release the session on a worker thread after Apply or when discarding the preview.
void transaction_service_client_release_request(const std::string &transaction_path);
// Queue session release so GTK cleanup does not block on D-Bus.
void transaction_service_client_release_request_async(const std::string &transaction_path);

#ifdef DNFUI_BUILD_TESTS
// Drop the cached connection so integration tests can stop their private session bus cleanly.
void transaction_service_client_reset_for_tests();

// Check session visibility using the cached daemon connection.
bool transaction_service_client_session_exists_for_tests(const std::string &transaction_path);

bool transaction_service_client_testonly_build_preview_from_item(const std::string &object_type,
                                                                 const std::string &action,
                                                                 const std::string &name,
                                                                 TransactionPreview &preview,
                                                                 std::string &error_out,
                                                                 const char *reason_skipped = nullptr);
bool transaction_service_client_testonly_verify_preview_keeps_required_daemon_server(const TransactionPreview &preview,
                                                                                     std::string &error_out);
bool transaction_service_client_testonly_build_upgrade_target_from_fields(const std::string &name,
                                                                          const std::string &epoch,
                                                                          const std::string &version,
                                                                          const std::string &release,
                                                                          const std::string &arch,
                                                                          const std::string &repo_id,
                                                                          const std::string &nevra,
                                                                          const std::string &full_nevra,
                                                                          DaemonUpgradeTarget &target_out,
                                                                          std::string &error_out);
bool transaction_service_client_testonly_verify_preview_keeps_running_app_package(const TransactionPreview &preview,
                                                                                  std::string &error_out);
// Exercise the cancellation check between the key import callback and daemon confirmation.
bool transaction_service_client_testonly_key_import_answer_after_callback(const TransactionKeyImportCallback &callback,
                                                                          GCancellable *cancellable,
                                                                          bool &confirmed_out);
GCancellable *transaction_service_client_testonly_key_import_confirmation_cancellable(bool confirmed,
                                                                                      GCancellable *cancellable);
std::string transaction_service_client_testonly_prepare_error_message(const std::string &remote_error,
                                                                      const std::string &daemon_message);
bool transaction_service_client_testonly_request_loads_available_repos(const TransactionRequest &request);
std::string transaction_service_client_testonly_apply_error_message(const std::string &remote_error,
                                                                    const std::string &daemon_message);
#endif
