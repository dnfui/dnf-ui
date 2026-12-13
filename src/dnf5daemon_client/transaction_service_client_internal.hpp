// -----------------------------------------------------------------------------
// transaction_service_client_internal.hpp
// Private helpers for the GUI-side transaction client.
// This is not a public API.
// It keeps raw D-Bus calls and wait handling out of the high-level preview and apply flow.
// -----------------------------------------------------------------------------
#pragma once

#include <gio/gio.h>

#include "transaction_service_client.hpp"
#include "transaction/transaction_preview.hpp"

#include <algorithm>
#include <functional>
#include <map>
#include <string>
#include <vector>

struct TransactionRequest;

// Match package identity across versions when checking whether a replaced package has an incoming counterpart.
inline bool
preview_section_contains_package_key(const std::vector<TransactionPreviewPackage> &packages,
                                     const TransactionPreviewPackage &pkg)
{
  const std::string key = pkg.name_arch_key();
  return std::any_of(packages.begin(), packages.end(), [&](const TransactionPreviewPackage &candidate) {
    return candidate.name_arch_key() == key;
  });
}

// The callbacks and cancellable are borrowed from the worker that owns the subscription.
struct TransactionServiceProgressForwarder {
  const std::function<void(const std::string &)> *progress_callback = nullptr;
  const TransactionApplyProgressCallback *progress_update_callback = nullptr;
  const TransactionKeyImportCallback *key_import_callback = nullptr;
  // Non-owning task cancellable used to avoid sending key approval after cancellation.
  GCancellable *cancellable = nullptr;
  std::string transaction_path;
  bool downloads_started = false;
  bool transaction_started = false;
  bool verify_started = false;
  bool prepare_started = false;
  int last_progress_percent = -1;
  // The waiting worker checks this error to stop resolve or Apply when key confirmation fails.
  std::string key_confirm_error;
  std::map<std::string, int> download_bucket_by_id;
  std::map<std::string, std::string> download_description_by_id;
};

// The returned connection reference belongs to the caller. The cache keeps its own reference.
GDBusConnection *transaction_service_client_connect(std::string &error_out);

bool transaction_service_client_start_transaction_request(GDBusConnection *connection,
                                                          const TransactionRequest &request,
                                                          std::string &transaction_path_out,
                                                          std::string &error_out,
                                                          GCancellable *cancellable);

bool transaction_service_client_start_upgrade_all_transaction_request(GDBusConnection *connection,
                                                                      std::string &transaction_path_out,
                                                                      std::string &error_out,
                                                                      GCancellable *cancellable);

// Subscribe to session signals first so resolve can receive and answer key import requests.
bool transaction_service_client_get_transaction_preview(GDBusConnection *connection,
                                                        const std::string &transaction_path,
                                                        TransactionServiceProgressForwarder *progress_forwarder,
                                                        GCancellable *cancellable,
                                                        TransactionPreview &preview_out,
                                                        std::string &error_out);

// Subscribe to session signals first. The session must have a resolved preview with the requested Apply mode.
bool transaction_service_client_start_apply_request(GDBusConnection *connection,
                                                    const std::string &transaction_path,
                                                    TransactionServiceProgressForwarder *progress_forwarder,
                                                    GCancellable *cancellable,
                                                    std::string &error_out,
                                                    bool offline);

bool transaction_service_client_release_transaction_request(GDBusConnection *connection,
                                                            const std::string &transaction_path,
                                                            std::string &error_out);

bool transaction_service_client_has_prepared_offline_updates_request(GDBusConnection *connection,
                                                                     const std::string &session_path,
                                                                     bool &prepared_out,
                                                                     std::string &error_out,
                                                                     GCancellable *cancellable);

bool transaction_service_client_discard_offline_request(GDBusConnection *connection,
                                                        const std::string &session_path,
                                                        std::string &error_out,
                                                        GCancellable *cancellable);

// IMPORTANT: The caller must omit the cancellable for rejection so the daemon receives the answer after cancellation.
bool transaction_service_client_confirm_key(GDBusConnection *connection,
                                            const std::string &transaction_path,
                                            const std::string &key_id,
                                            bool confirmed,
                                            GCancellable *cancellable,
                                            std::string &error_out);

bool transaction_service_client_list_daemon_upgrade_targets(GDBusConnection *connection,
                                                            GCancellable *cancellable,
                                                            std::vector<DaemonUpgradeTarget> &targets_out,
                                                            std::string &error_out);

// Subscribe on the worker's thread-default main context before resolve or Apply.
// IMPORTANT: Unsubscribe before destroying the progress forwarder. Signals are filtered by session argument.
guint transaction_service_client_subscribe_progress(GDBusConnection *connection,
                                                    const std::string &transaction_path,
                                                    TransactionServiceProgressForwarder *progress_forwarder);
