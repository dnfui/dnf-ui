// -----------------------------------------------------------------------------
// src/ui/repository/repository_apply_model.hpp
// Repository apply planning helpers
// -----------------------------------------------------------------------------
#pragma once

#include "dnf5daemon_client/repository_service_client.hpp"
#include "dnf_backend/base_manager.hpp"

#include <string>
#include <vector>

struct RepositoryChangePlan {
  std::vector<std::string> enable_ids;
  std::vector<std::string> disable_ids;
  std::string error;
  // IMPORTANT: An invalid plan may contain partial changes. Do not send them to the daemon.
  bool valid = true;
};

enum class RepositoryBackendSyncResult {
  LIVE_METADATA,
  CACHED_METADATA,
  INSTALLED_ONLY,
  FAILED,
};

enum class RepositoryWriteOutcome {
  NOT_ATTEMPTED,
  SUCCEEDED,
  PARTIAL,
  FAILED,
};

enum class RepositoryVerificationOutcome {
  NOT_RUN,
  CONFIRMED,
  MISMATCH,
  UNAVAILABLE,
};

// Compare against a fresh daemon list so only outstanding changes are sent.
// Reject the plan if a requested repository no longer exists.
RepositoryChangePlan repository_apply_plan_changes(const std::vector<RepositoryInfo> &repositories,
                                                   const std::vector<std::string> &requested_enable_ids,
                                                   const std::vector<std::string> &requested_disable_ids);

bool repository_apply_requested_states_match(const std::vector<RepositoryInfo> &repositories,
                                             const std::vector<std::string> &repo_ids,
                                             bool enabled);

// Verify the original request, including repositories that already matched before writing.
bool repository_apply_requested_states_match(const std::vector<RepositoryInfo> &repositories,
                                             const std::vector<std::string> &enable_ids,
                                             const std::vector<std::string> &disable_ids);

RepositoryBackendSyncResult repository_apply_backend_sync_result(BaseRepoState repo_state);

// Classify the reported write results, not the actual repository state.
// A failed call may still have changed repository configuration.
RepositoryWriteOutcome repository_apply_write_outcome(const RepositoryWriteResult &write_result);
