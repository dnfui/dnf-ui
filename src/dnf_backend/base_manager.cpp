// SPDX-License-Identifier: MIT
// Owns the cached libdnf5 Base and controls access to it from worker threads.
#include "dnf_backend/base_manager.hpp"
#include "debug_trace.hpp"
#include "i18n.hpp"
#include "logging.hpp"

#include <libdnf5/base/base.hpp>
#include <libdnf5/common/exception.hpp>
#include <libdnf5/conf/const.hpp>
#include <libdnf5/repo/download_callbacks.hpp>
#include <libdnf5/repo/repo.hpp>
#include <libdnf5/repo/repo_cache.hpp>
#include <libdnf5/repo/repo_query.hpp>
#include <libdnf5/rpm/package_query.hpp>

#include <algorithm>
#include <cstdlib>
#include <chrono>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <system_error>
#include <thread>
#include <unordered_set>

#ifdef __GLIBC__
#include <malloc.h>
#endif

// Request file ownership metadata before loading repositories. Ordinary package queries do not need file lists.
void
base_manager_enable_filelists_metadata(libdnf5::Base &base)
{
  base.get_config().get_optional_metadata_types_option().add_item(libdnf5::Option::Priority::RUNTIME,
                                                                  libdnf5::METADATA_TYPE_FILELISTS);
}

namespace {

// FULL loads enabled repositories normally.
// CONFIGURED_CACHE_ONLY_METADATA reads cached metadata from the configured cache directory.
// CACHE_ONLY_METADATA reads cached metadata from the system cache directory.
// SYSTEM_ONLY reads only the local rpmdb.
enum class RepoLoadMode {
  FULL,
  CONFIGURED_CACHE_ONLY_METADATA,
  CACHE_ONLY_METADATA,
  SYSTEM_ONLY,
};

struct BuiltBase {
  std::shared_ptr<libdnf5::Base> base;
  BaseRepoState repo_state = BaseRepoState::LIVE_METADATA;
  bool repository_restricted = false;
  bool from_system_cache = false;
};

struct DownloadProgressState {
  std::string description;
  int last_reported_bucket = -1;
};

// Check cancellation when libdnf invokes a download callback. Returning ABORT stops the current transfer.
// NOTE: Cancellation cannot interrupt libdnf while it is doing work that does not invoke these callbacks.
class CancelableDownloadCallbacks : public libdnf5::repo::DownloadCallbacks {
  public:
  CancelableDownloadCallbacks(GCancellable *cancellable, BaseProgressCallback progress_callback)
      : cancellable(cancellable)
      , progress_callback(std::move(progress_callback))
  {
  }

  ~CancelableDownloadCallbacks() override
  {
    std::lock_guard<std::mutex> guard(downloads_mutex);
    // Cancellation may leave downloads that never reached the end callback.
    for (auto *state : active_downloads) {
      delete state;
    }
    active_downloads.clear();
  }

  void *add_new_download(void *, const char *description, double) override
  {
    auto *state = new DownloadProgressState;
    state->description = description ? description : _("repository metadata");
    {
      std::lock_guard<std::mutex> guard(downloads_mutex);
      active_downloads.insert(state);
    }
    emit_progress(std::string(_("Downloading: ")) + state->description);
    return state;
  }

  int progress(void *user_cb_data, double total_to_download, double downloaded) override
  {
    trace_cancel_once("progress");
    auto *state = static_cast<DownloadProgressState *>(user_cb_data);
    std::string progress_message;

    if (state && total_to_download > 0.0) {
      std::lock_guard<std::mutex> guard(downloads_mutex);
      if (active_downloads.find(state) == active_downloads.end()) {
        return g_cancellable_is_cancelled(cancellable) ? libdnf5::repo::DownloadCallbacks::ABORT
                                                       : libdnf5::repo::DownloadCallbacks::OK;
      }

      int percent = static_cast<int>((downloaded * 100.0) / total_to_download);
      percent = std::clamp(percent, 0, 100);
      int bucket = percent / 10;

      // Report progress when it crosses a ten percent boundary to avoid flooding the UI.
      if (bucket > state->last_reported_bucket) {
        state->last_reported_bucket = bucket;
        progress_message =
            std::string(_("Download progress: ")) + state->description + " (" + std::to_string(percent) + "%)";
      }
    }
    emit_progress(progress_message);
    return g_cancellable_is_cancelled(cancellable) ? libdnf5::repo::DownloadCallbacks::ABORT
                                                   : libdnf5::repo::DownloadCallbacks::OK;
  }

  int end(void *user_cb_data, TransferStatus status, const char *msg) override
  {
    trace_cancel_once("end");
    auto *state = static_cast<DownloadProgressState *>(user_cb_data);
    std::unique_ptr<DownloadProgressState> owned_state;
    {
      std::lock_guard<std::mutex> guard(downloads_mutex);
      if (active_downloads.erase(state) != 0) {
        owned_state.reset(state);
      }
    }

    const std::string description = owned_state ? owned_state->description : _("repository metadata");
    if (status == TransferStatus::SUCCESSFUL || status == TransferStatus::ALREADYEXISTS) {
      emit_progress(std::string(_("Download ready: ")) + description);
    } else if (msg && msg[0] != '\0') {
      emit_progress(msg);
    }
    return libdnf5::repo::DownloadCallbacks::OK;
  }

  int mirror_failure(void *, const char *msg, const char *, const char *) override
  {
    trace_cancel_once("mirror failure");
    if (msg && msg[0] != '\0') {
      emit_progress(msg);
    }
    return g_cancellable_is_cancelled(cancellable) ? libdnf5::repo::DownloadCallbacks::ABORT
                                                   : libdnf5::repo::DownloadCallbacks::OK;
  }

  private:
  // DEBUG: Several callbacks may observe Stop before loading ends. Log cancellation only once.
  void trace_cancel_once(const char *callback_name)
  {
    if (!g_cancellable_is_cancelled(cancellable)) {
      return;
    }

#ifndef DNFUI_DEBUG_TRACE
    (void)callback_name;
#endif
    bool expected = false;
    if (cancel_trace_written.compare_exchange_strong(expected, true, std::memory_order_relaxed)) {
      DNFUI_TRACE("BaseManager repository refresh stop requested from %s callback", callback_name);
    }
  }

  void emit_progress(const std::string &message)
  {
    if (progress_callback && !message.empty()) {
      progress_callback(message);
    }
  }

  // Borrowed from the caller until repository loading finishes.
  GCancellable *cancellable;
  BaseProgressCallback progress_callback;
  std::atomic<bool> cancel_trace_written { false };
  // libdnf returns the download state pointer to progress and end callbacks.
  // Track active states to avoid accessing or freeing a state after the end callback removed it.
  std::mutex downloads_mutex;
  std::unordered_set<DownloadProgressState *> active_downloads;
};

// IMPORTANT: Remove the callbacks on success and failure. The Base can outlive the caller's cancellable and state.
class DownloadCallbacksReset {
  public:
  explicit DownloadCallbacksReset(libdnf5::Base &base)
      : base(base)
  {
  }

  ~DownloadCallbacksReset()
  {
    base.set_download_callbacks(std::unique_ptr<libdnf5::repo::DownloadCallbacks>());
  }

  private:
  libdnf5::Base &base;
};

static void
throw_if_base_operation_cancelled(GCancellable *cancellable, const char *message)
{
  if (g_cancellable_is_cancelled(cancellable)) {
    DNFUI_TRACE("BaseManager operation stop observed");
    throw BaseOperationCancelled(message ? message : "Base operation was cancelled.");
  }
}

static void
throw_if_rebuild_cancelled(GCancellable *cancellable)
{
  throw_if_base_operation_cancelled(cancellable, "Repository refresh was cancelled.");
}

static std::shared_ptr<libdnf5::Base>
create_configured_base(RepoLoadMode mode, bool load_changelog_metadata = false, bool load_filelists_metadata = false)
{
  DNFUI_TRACE("BaseManager initialize start");

  auto base = std::make_shared<libdnf5::Base>();
  DNFUI_TRACE("BaseManager load config start");
  base->load_config();
  DNFUI_TRACE("BaseManager load config done");

  // IMPORTANT: Keep plugins disabled. The daemon owns transaction plugin execution.
  // Loading updated plugin libraries into a process still using an older libdnf5 version is unsafe.
  base->get_config().get_plugins_option().set(false);

  if (mode == RepoLoadMode::CACHE_ONLY_METADATA || mode == RepoLoadMode::CONFIGURED_CACHE_ONLY_METADATA) {
    // Use existing metadata without refreshing it when live repository loading fails.
    base->get_config().get_cacheonly_option().set("metadata");
    // System-cache fallback reads the metadata maintained by system package management.
    if (mode == RepoLoadMode::CACHE_ONLY_METADATA) {
      base->get_config().get_cachedir_option().set(base->get_config().get_system_cachedir_option().get_value());
    }
  }

  if (load_filelists_metadata && mode != RepoLoadMode::SYSTEM_ONLY) {
    base_manager_enable_filelists_metadata(*base);
  }

  if (load_changelog_metadata && mode != RepoLoadMode::SYSTEM_ONLY) {
    base->get_config().get_optional_metadata_types_option().add_item(libdnf5::Option::Priority::RUNTIME,
                                                                     libdnf5::METADATA_TYPE_OTHER);
  }

#ifdef DNFUI_BUILD_TESTS
  // Keep fixture repositories and both cache directories separate from the host configuration.
  if (const char *repos_dir = std::getenv("DNFUI_TEST_REPOS_DIR")) {
    base->get_config().get_reposdir_option().set(std::vector<std::string> { repos_dir });
  }
  if (const char *cache_dir = std::getenv("DNFUI_TEST_CACHE_DIR")) {
    base->get_config().get_cachedir_option().set(cache_dir);
  }
  if (mode == RepoLoadMode::CACHE_ONLY_METADATA) {
    if (const char *system_cache_dir = std::getenv("DNFUI_TEST_SYSTEM_CACHE_DIR")) {
      base->get_config().get_cachedir_option().set(system_cache_dir);
    }
  }
#endif

  DNFUI_TRACE("BaseManager setup start");
  base->setup();
  DNFUI_TRACE("BaseManager setup done");

  auto repo_sack = base->get_repo_sack();
  DNFUI_TRACE("BaseManager create repos start");
#ifdef DNFUI_BUILD_TESTS
  // An explicit fixture repository must also exclude repositories defined in the main DNF configuration.
  if (const char *repos_dir = std::getenv("DNFUI_TEST_REPOS_DIR")) {
    repo_sack->create_repos_from_dir(repos_dir);
  } else if (!std::getenv("DNFUI_TEST_PROVIDER_REPO_URL")) {
    repo_sack->create_repos_from_system_configuration();
  }
#else
  repo_sack->create_repos_from_system_configuration();
#endif
#ifdef DNFUI_BUILD_TESTS
  if (const char *repo_url = std::getenv("DNFUI_TEST_PROVIDER_REPO_URL"); repo_url && *repo_url) {
    auto repo = repo_sack->create_repo("dnfui-filelists-cache-test");
    repo->get_config().get_baseurl_option().set(std::vector<std::string> { repo_url });
    repo->get_config().get_enabled_option().set(true);
    repo->get_config().get_skip_if_unavailable_option().set(true);
  }
#endif

  if (load_filelists_metadata && mode != RepoLoadMode::SYSTEM_ONLY) {
    // IMPORTANT: File searches must report missing metadata rather than silently skip an enabled repository.
    libdnf5::repo::RepoQuery enabled_repos(*base);
    enabled_repos.filter_enabled(true);
    enabled_repos.filter_type(libdnf5::repo::Repo::Type::AVAILABLE);
    for (auto repo : enabled_repos) {
      repo->get_config().get_skip_if_unavailable_option().set(false);
    }
  }

  DNFUI_TRACE("BaseManager create repos done");

  return base;
}

// Follow DNF's expire-cache behavior: mark cached metadata for a freshness check rather than deleting it.
static void
expire_repository_metadata_cache(libdnf5::Base &base)
{
  const std::filesystem::path cachedir { base.get_config().get_cachedir_option().get_value() };
  DNFUI_TRACE("BaseManager repository cache expiration start cachedir=%s", cachedir.string().c_str());

  std::error_code iter_error;
  const std::filesystem::directory_iterator cache_dirs(cachedir, iter_error);

  if (iter_error) {
    // A fresh system or a cleaned cache may have no directory yet. Log other errors and continue loading.
    if (iter_error != std::errc::no_such_file_or_directory) {
      dnfui_log(DnfuiLogLevel::WARNING,
                "Failed to read repository cache directory " + cachedir.string() + ": " + iter_error.message());
      DNFUI_TRACE("BaseManager failed to read repository cache directory %s: %s",
                  cachedir.string().c_str(),
                  iter_error.message().c_str());
    }
    return;
  }

  for (const auto &dir_entry : cache_dirs) {
    std::error_code entry_error;
    if (!dir_entry.is_directory(entry_error)) {
      if (entry_error) {
        const std::string path = dir_entry.path().string();
        dnfui_log(DnfuiLogLevel::WARNING,
                  "Failed to inspect repository cache path " + path + ": " + entry_error.message());
        DNFUI_TRACE(
            "BaseManager failed to inspect repo cache path %s: %s", path.c_str(), entry_error.message().c_str());
      }
      continue;
    }

    const std::string path = dir_entry.path().string();

    try {
      libdnf5::repo::RepoCache cache(base.get_weak_ptr(), dir_entry.path());
      cache.write_attribute(libdnf5::repo::RepoCache::ATTRIBUTE_EXPIRED);
      DNFUI_TRACE("BaseManager marked repository cache expired path=%s", path.c_str());
    } catch (const std::exception &e) {
      // Expiration failure must not prevent a normal load or fallback to cached metadata or the rpmdb.
      dnfui_log(DnfuiLogLevel::WARNING,
                "Failed to expire repository cache " + path + ": " +
                    libdnf5::format(e, libdnf5::FormatDetailLevel::WithDomainAndName));
      DNFUI_TRACE("BaseManager failed to expire repo cache %s: %s", path.c_str(), e.what());
    }
  }

  DNFUI_TRACE("BaseManager finished repository metadata cache expiration attempt");
}

static void
load_repo_data(libdnf5::Base &base, RepoLoadMode mode, GCancellable *cancellable, bool load_changelog_metadata)
{
  auto repo_sack = base.get_repo_sack();

#ifdef DNFUI_BUILD_TESTS
  // Simulate load failures to exercise fallback without relying on network availability.
  if (mode == RepoLoadMode::FULL) {
    const char *force_failure = std::getenv("DNFUI_TEST_FORCE_FULL_REPO_LOAD_FAILURE");
    if (force_failure && std::string(force_failure) == "1") {
      throw std::runtime_error("forced full repo load failure");
    }
  } else if (mode == RepoLoadMode::CACHE_ONLY_METADATA || mode == RepoLoadMode::CONFIGURED_CACHE_ONLY_METADATA) {
    const char *force_failure = std::getenv("DNFUI_TEST_FORCE_CACHEONLY_REPO_LOAD_FAILURE");
    if (force_failure && std::string(force_failure) == "1") {
      throw std::runtime_error("forced cache-only repo load failure");
    }
  }
#endif

  // Check Stop before loading and again after libdnf returns, even if loading succeeded.
  throw_if_rebuild_cancelled(cancellable);
  DNFUI_TRACE("BaseManager load repos start mode=%d", static_cast<int>(mode));
  if (mode == RepoLoadMode::SYSTEM_ONLY) {
    repo_sack->load_repos(libdnf5::repo::Repo::Type::SYSTEM);
  } else if (load_changelog_metadata) {
    // The normal Base has already been checked for an installed changelog.
    repo_sack->load_repos(libdnf5::repo::Repo::Type::AVAILABLE);
  } else {
    repo_sack->load_repos();
  }
  DNFUI_TRACE("BaseManager load repos done mode=%d", static_cast<int>(mode));
  throw_if_rebuild_cancelled(cancellable);
}

} // namespace

static BuiltBase
build_base_for_mode(RepoLoadMode mode,
                    BaseRefreshMode refresh_mode,
                    GCancellable *cancellable,
                    BaseProgressCallback progress_callback,
                    bool load_changelog_metadata = false,
                    bool load_filelists_metadata = false,
                    const std::string &changelog_repo_id = {},
                    const std::string &excluded_repo_id = {})
{
  BuiltBase result;
  DNFUI_TRACE(
      "BaseManager build base start mode=%d refresh=%d", static_cast<int>(mode), static_cast<int>(refresh_mode));
  throw_if_rebuild_cancelled(cancellable);
  result.base = create_configured_base(mode, load_changelog_metadata, load_filelists_metadata);
  if (!changelog_repo_id.empty()) {
    // Limit only the private changelog Base. Never enable a repository that the user disabled.
    libdnf5::repo::RepoQuery repositories(*result.base);
    repositories.filter_enabled(true);
    repositories.filter_type(libdnf5::repo::Repo::Type::AVAILABLE);
    libdnf5::repo::RepoQuery selected(repositories);
    selected.filter_id(changelog_repo_id);
    if (!selected.empty()) {
      result.repository_restricted = true;
      for (auto repo : repositories) {
        if (repo->get_id() != changelog_repo_id) {
          repo->disable();
        }
      }
    }
  } else if (!excluded_repo_id.empty()) {
    // The first attempt already established that this repository supplied no packages.
    libdnf5::repo::RepoQuery repositories(*result.base);
    repositories.filter_enabled(true);
    repositories.filter_type(libdnf5::repo::Repo::Type::AVAILABLE);
    repositories.filter_id(excluded_repo_id);
    for (auto repo : repositories) {
      repo->disable();
    }
  }

  const bool has_download_callbacks = cancellable || static_cast<bool>(progress_callback);
  if (has_download_callbacks) {
    result.base->set_download_callbacks(
        std::make_unique<CancelableDownloadCallbacks>(cancellable, std::move(progress_callback)));
  }
  std::optional<DownloadCallbacksReset> download_callbacks_reset;
  if (has_download_callbacks) {
    download_callbacks_reset.emplace(*result.base);
  }
  // Force a freshness check only during normal repository loading, not during cache-only recovery.
  if (mode == RepoLoadMode::FULL && refresh_mode == BaseRefreshMode::FORCE_METADATA_CHECK) {
    throw_if_rebuild_cancelled(cancellable);
    expire_repository_metadata_cache(*result.base);
  }
  load_repo_data(*result.base, mode, cancellable, load_changelog_metadata);
  result.from_system_cache = mode == RepoLoadMode::CACHE_ONLY_METADATA;
  if (mode == RepoLoadMode::CACHE_ONLY_METADATA || mode == RepoLoadMode::CONFIGURED_CACHE_ONLY_METADATA) {
    result.repo_state = BaseRepoState::CACHED_METADATA;
  } else if (mode == RepoLoadMode::SYSTEM_ONLY) {
    result.repo_state = BaseRepoState::INSTALLED_ONLY;
  }
  DNFUI_TRACE(
      "BaseManager initialize done mode=%d state=%d", static_cast<int>(mode), static_cast<int>(result.repo_state));
  return result;
}

// File searches use a separate Base so ordinary queries retain their existing cached metadata.
// Do not fall back to installed-only data because that would silently omit files from available packages.
static BuiltBase
build_filelists_base(GCancellable *cancellable)
{
  try {
    return build_base_for_mode(RepoLoadMode::FULL, BaseRefreshMode::NORMAL, cancellable, {}, false, true);
  } catch (const BaseOperationCancelled &) {
    throw;
  } catch (const std::exception &error) {
    // libdnf may report cancellation as a load error. Do not retry after Stop.
    throw_if_rebuild_cancelled(cancellable);
    DNFUI_TRACE("BaseManager file search repo load failed, trying cached filelists: %s", error.what());
  }

  // Reuse file lists downloaded by this user before trying the system cache.
  for (const RepoLoadMode mode : { RepoLoadMode::CONFIGURED_CACHE_ONLY_METADATA, RepoLoadMode::CACHE_ONLY_METADATA }) {
    try {
      return build_base_for_mode(mode, BaseRefreshMode::NORMAL, cancellable, {}, false, true);
    } catch (const BaseOperationCancelled &) {
      throw;
    } catch (const std::exception &cache_error) {
      throw_if_rebuild_cancelled(cancellable);
      DNFUI_TRACE(
          "BaseManager cached file search repo load failed mode=%d: %s", static_cast<int>(mode), cache_error.what());
    }
  }

  throw std::runtime_error(_("File search needs file lists that are unavailable in the cached repository metadata."));
}

// A cache-only load can succeed without loading any repositories if unavailable repositories are skipped.
static bool
has_loaded_available_repo_metadata(libdnf5::Base &base)
{
  libdnf5::repo::RepoQuery repositories(base);
  repositories.filter_enabled(true);
  repositories.filter_type(libdnf5::repo::Repo::Type::AVAILABLE);
  for (auto repo : repositories) {
    if (!repo->get_metadata_path("primary").empty()) {
      return true;
    }
  }
  return false;
}

// Keep ordinary package queries usable offline, even if only installed packages can be loaded.
static BuiltBase
build_base_with_offline_fallback(BaseRefreshMode refresh_mode = BaseRefreshMode::NORMAL,
                                 GCancellable *cancellable = nullptr,
                                 BaseProgressCallback progress_callback = {},
                                 bool load_changelog_metadata = false,
                                 const std::string &changelog_repo_id = {},
                                 const std::string &excluded_repo_id = {})
{
  try {
    return build_base_for_mode(RepoLoadMode::FULL,
                               refresh_mode,
                               cancellable,
                               progress_callback,
                               load_changelog_metadata,
                               false,
                               changelog_repo_id,
                               excluded_repo_id);
  } catch (const BaseOperationCancelled &) {
    // IMPORTANT: Cancellation must end the operation rather than start another load attempt.
    DNFUI_TRACE("BaseManager live repo load stopped before fallback");
    throw;
  } catch (const std::exception &repo_error) {
    throw_if_rebuild_cancelled(cancellable);
    DNFUI_TRACE("BaseManager load repos failed: %s", repo_error.what());
    dnfui_log(DnfuiLogLevel::WARNING,
              "Live repository load failed, retrying from cached metadata: " +
                  libdnf5::format(repo_error, libdnf5::FormatDetailLevel::WithDomainAndName));
    DNFUI_TRACE("BaseManager live repo load failed, trying cached metadata fallback: %s", repo_error.what());

    // NOTE: Ordinary queries prefer the system cache because the configured cache may be incomplete.
    // File searches instead try their own cached file lists first.
    for (const RepoLoadMode mode :
         { RepoLoadMode::CACHE_ONLY_METADATA, RepoLoadMode::CONFIGURED_CACHE_ONLY_METADATA }) {
      const char *cache_source = mode == RepoLoadMode::CACHE_ONLY_METADATA ? "system" : "configured";
      try {
        BuiltBase cached = build_base_for_mode(mode, BaseRefreshMode::NORMAL, cancellable, {}, load_changelog_metadata);
        if (!has_loaded_available_repo_metadata(*cached.base)) {
          throw std::runtime_error("No enabled repository metadata was loaded from the cache.");
        }
        dnfui_log(DnfuiLogLevel::MESSAGE,
                  std::string("Loaded repository metadata from the ") + cache_source + " cache.");
        return cached;
      } catch (const BaseOperationCancelled &) {
        DNFUI_TRACE("BaseManager cached repo load stopped before fallback");
        throw;
      } catch (const std::exception &cache_error) {
        throw_if_rebuild_cancelled(cancellable);
        dnfui_log(DnfuiLogLevel::WARNING,
                  std::string("Could not load repository metadata from the ") + cache_source +
                      " cache: " + libdnf5::format(cache_error, libdnf5::FormatDetailLevel::WithDomainAndName));
        DNFUI_TRACE("BaseManager %s cache repo load failed: %s", cache_source, cache_error.what());
      }
    }

    try {
      dnfui_log(DnfuiLogLevel::MESSAGE, "Repository metadata unavailable, loading installed packages only.");
      BuiltBase installed = build_base_for_mode(
          RepoLoadMode::SYSTEM_ONLY, BaseRefreshMode::NORMAL, cancellable, {}, load_changelog_metadata);
      dnfui_log(DnfuiLogLevel::MESSAGE, "Loaded installed packages without repository metadata.");
      return installed;
    } catch (const BaseOperationCancelled &) {
      DNFUI_TRACE("BaseManager system-only load stopped");
      throw;
    } catch (const std::exception &fallback_error) {
      dnfui_log(DnfuiLogLevel::ERROR,
                "System-only backend initialization failed: " +
                    libdnf5::format(fallback_error, libdnf5::FormatDetailLevel::WithDomainAndName));
      DNFUI_TRACE("BaseManager system-only load failed: %s", fallback_error.what());
      throw std::runtime_error(
          _("Package data could not be loaded. Repository metadata and installed packages are unavailable."));
    }
  }
}

// Ask glibc to return unused heap pages after releasing large libdnf metadata allocations.
static void
trim_free_heap()
{
#ifdef __GLIBC__
  malloc_trim(0);
#endif
}

TemporaryBaseRead::TemporaryBaseRead(std::shared_ptr<libdnf5::Base> &&base_ptr,
                                     BaseGuard &&base_guard,
                                     BaseRepoState state)
    : base(std::move(base_ptr))
    , guard(std::move(base_guard))
    , repo_state(state)
{
}

TemporaryBaseRead::~TemporaryBaseRead()
{
  if (!base) {
    return;
  }
  // IMPORTANT: Destroy the Base here, before member destruction releases the guard.
  base.reset();
  trim_free_heap();
}

BaseManager &
BaseManager::instance()
{
  static BaseManager mgr;
  return mgr;
}

BaseRepoState
dnf_backend_load_metadata(GCancellable *cancellable)
{
  return BaseManager::instance().acquire_read(cancellable).repo_state;
}

uint64_t
dnf_backend_current_generation()
{
  return BaseManager::instance().current_generation();
}

BaseRepoState
dnf_backend_rebuild_metadata(BaseRefreshMode refresh_mode,
                             GCancellable *cancellable,
                             BaseProgressCallback progress_callback)
{
  return BaseManager::instance().rebuild(refresh_mode, cancellable, std::move(progress_callback));
}

void
dnf_backend_drop_cached_base(GCancellable *cancellable, bool trim_when_empty)
{
  BaseManager::instance().drop_cached_base(cancellable, trim_when_empty);
}

BaseRepoState
BaseManager::current_repo_state() const
{
  std::lock_guard<std::mutex> lock(base_mutex);
  return repo_state;
}

BaseRead
BaseManager::acquire_read()
{
  std::unique_lock<std::mutex> lock(base_mutex);
  if (!base_ptr) {
    ensure_base_initialized();
  }
  if (!base_ptr) {
    throw std::runtime_error("DNF backend not initialized (Base is null).");
  }

  return { *base_ptr, BaseGuard(std::move(lock)), repo_state };
}

BaseRead
BaseManager::acquire_read(GCancellable *cancellable)
{
  // Poll the lock so Stop can cancel a query waiting behind another Base operation.
  std::unique_lock<std::mutex> lock(base_mutex, std::defer_lock);
  while (!lock.try_lock()) {
    throw_if_base_operation_cancelled(cancellable, "Package query was cancelled.");
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }

  throw_if_base_operation_cancelled(cancellable, "Package query was cancelled.");
  if (!base_ptr) {
    ensure_base_initialized(cancellable);
  }
  throw_if_base_operation_cancelled(cancellable, "Package query was cancelled.");
  if (!base_ptr) {
    throw std::runtime_error("DNF backend not initialized (Base is null).");
  }

  return { *base_ptr, BaseGuard(std::move(lock)), repo_state };
}

TemporaryBaseRead
BaseManager::acquire_filelists_read(GCancellable *cancellable)
{
  std::unique_lock<std::mutex> lock(base_mutex, std::defer_lock);
  while (!lock.try_lock()) {
    throw_if_base_operation_cancelled(cancellable, "Package query was cancelled.");
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }

  throw_if_base_operation_cancelled(cancellable, "Package query was cancelled.");
  BuiltBase filelists_base = build_filelists_base(cancellable);
  throw_if_base_operation_cancelled(cancellable, "Package query was cancelled.");

  return TemporaryBaseRead(std::move(filelists_base.base), BaseGuard(std::move(lock)), filelists_base.repo_state);
}

TemporaryBaseRead
BaseManager::acquire_system_only_read()
{
  std::unique_lock<std::mutex> lock(base_mutex);
  auto built_base = build_initialized_system_only_base();
  if (!built_base) {
    throw std::runtime_error("System-only backend initialization failed (Base is null).");
  }

  return TemporaryBaseRead(std::move(built_base), BaseGuard(std::move(lock)), BaseRepoState::INSTALLED_ONLY);
}

TemporaryBaseRead
BaseManager::acquire_system_only_read_after_dropping_cached_base()
{
  // IMPORTANT: Hold the same lock through invalidation and the rpmdb scan.
  // Otherwise another worker could recreate the cached Base before the scan finishes.
  std::unique_lock<std::mutex> lock(base_mutex);
  base_ptr.reset();
  repository_metadata_complete.reset();
  trim_free_heap();

  auto built_base = build_initialized_system_only_base();
  if (!built_base) {
    throw std::runtime_error("System-only backend initialization failed (Base is null).");
  }

  return TemporaryBaseRead(std::move(built_base), BaseGuard(std::move(lock)), BaseRepoState::INSTALLED_ONLY);
}

std::shared_ptr<libdnf5::Base>
BaseManager::build_transaction_history_base()
{
  std::unique_lock<std::mutex> lock(base_mutex);
  auto built_base = build_initialized_system_only_base();
  if (!built_base) {
    throw std::runtime_error("Transaction history backend initialization failed (Base is null).");
  }

  libdnf5::Base *raw_base = built_base.get();
  return std::shared_ptr<libdnf5::Base>(raw_base, [this, base = std::move(built_base)](libdnf5::Base *) mutable {
    std::unique_lock<std::mutex> lock(base_mutex);
    base.reset();
    trim_free_heap();
  });
}

// LIVE_METADATA can include skipped repositories. Check package membership once per normal Base.
static bool
normal_repository_metadata_complete(libdnf5::Base &base)
{
  libdnf5::repo::RepoQuery repositories(base);
  repositories.filter_enabled(true);
  repositories.filter_type(libdnf5::repo::Repo::Type::AVAILABLE);
  std::unordered_set<std::string> pending;
  for (auto repo : repositories) {
    if (repo->get_config().get_skip_if_unavailable_option().get_value()) {
      pending.insert(repo->get_id());
    }
  }
  if (pending.empty()) {
    return true;
  }

  libdnf5::rpm::PackageQuery packages(base, libdnf5::rpm::PackageQuery::ExcludeFlags::IGNORE_EXCLUDES);
  packages.filter_available();
  for (const auto &pkg : packages) {
    pending.erase(pkg.get_repo_id());
    if (pending.empty()) {
      return true;
    }
  }

  // An empty repository cannot be distinguished from a skipped one through this query.
  return false;
}

std::unique_lock<std::mutex>
BaseManager::lock_for_changelog(GCancellable *cancellable)
{
  std::unique_lock<std::mutex> lock(base_mutex, std::defer_lock);
  while (!lock.try_lock()) {
    throw_if_base_operation_cancelled(cancellable, "Changelog query was cancelled.");
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }

  throw_if_base_operation_cancelled(cancellable, "Changelog query was cancelled.");
  return lock;
}

TemporaryBaseRead
BaseManager::acquire_changelog_read(GCancellable *cancellable,
                                    const std::string &repo_id,
                                    const std::string &excluded_repo_id)
{
  auto lock = lock_for_changelog(cancellable);
  std::string restricted_repo_id;
  if (!repo_id.empty() && base_ptr && repo_state == BaseRepoState::LIVE_METADATA) {
    if (!repository_metadata_complete.has_value()) {
      repository_metadata_complete = normal_repository_metadata_complete(*base_ptr);
    }
    if (*repository_metadata_complete) {
      restricted_repo_id = repo_id;
    }
  }

  BuiltBase built = build_base_with_offline_fallback(
      BaseRefreshMode::NORMAL, cancellable, {}, true, restricted_repo_id, excluded_repo_id);
  if (!built.base) {
    throw std::runtime_error("Changelog backend initialization failed (Base is null).");
  }

  TemporaryBaseRead read(std::move(built.base), BaseGuard(std::move(lock)), built.repo_state);
  read.repository_restricted = built.repository_restricted;
  read.from_system_cache = built.from_system_cache;
  throw_if_base_operation_cancelled(cancellable, "Changelog query was cancelled.");
  return read;
}

std::optional<TemporaryBaseRead>
BaseManager::acquire_configured_changelog_cache(GCancellable *cancellable)
{
  auto lock = lock_for_changelog(cancellable);
  try {
    BuiltBase built = build_base_for_mode(
        RepoLoadMode::CONFIGURED_CACHE_ONLY_METADATA, BaseRefreshMode::NORMAL, cancellable, {}, true);
    throw_if_base_operation_cancelled(cancellable, "Changelog query was cancelled.");
    return TemporaryBaseRead(std::move(built.base), BaseGuard(std::move(lock)), built.repo_state);
  } catch (const BaseOperationCancelled &) {
    throw;
  } catch (const std::exception &error) {
    throw_if_base_operation_cancelled(cancellable, "Changelog query was cancelled.");
    DNFUI_TRACE("Could not read the configured changelog cache: %s", error.what());
    return std::nullopt;
  }
}

BaseRepoState
BaseManager::rebuild(BaseRefreshMode refresh_mode, GCancellable *cancellable, BaseProgressCallback progress_callback)
{
  // Allow Stop while waiting for another Base operation to finish.
  std::unique_lock<std::mutex> lock(base_mutex, std::defer_lock);
  while (!lock.try_lock()) {
    throw_if_rebuild_cancelled(cancellable);
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }

  throw_if_rebuild_cancelled(cancellable);

  // Keep the last usable Base until a replacement has loaded successfully, including any offline fallback.
  BuiltBase rebuilt = build_base_with_offline_fallback(refresh_mode, cancellable, std::move(progress_callback));
  if (!rebuilt.base) {
    throw std::runtime_error("Repository rebuild failed (Base is null).");
  }

  // Stop may arrive after the load finishes, while the replacement is still private.
  throw_if_rebuild_cancelled(cancellable);

  base_ptr = rebuilt.base;
  repo_state = rebuilt.repo_state;
  repository_metadata_complete.reset();

  // IMPORTANT: Advance the generation only after publishing the replacement so readers can reject outdated results.
  generation.fetch_add(1, std::memory_order_relaxed);
  return rebuilt.repo_state;
}

void
BaseManager::drop_cached_base(GCancellable *cancellable, bool trim_when_empty)
{
  {
    std::unique_lock<std::mutex> lock(base_mutex, std::defer_lock);
    if (cancellable) {
      while (!lock.try_lock()) {
        if (g_cancellable_is_cancelled(cancellable)) {
          return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
      }

      // A newer query may have cancelled this release while it was waiting for the lock.
      if (g_cancellable_is_cancelled(cancellable)) {
        return;
      }
    } else {
      lock.lock();
    }

    if (!base_ptr && !trim_when_empty) {
      return;
    }
    base_ptr.reset();
    repository_metadata_complete.reset();
  }

  trim_free_heap();
}

#ifdef DNFUI_BUILD_TESTS
void
BaseManager::initialize_system_only_base_for_tests()
{
  std::unique_lock<std::mutex> lock(base_mutex);
  if (!base_ptr) {
    base_ptr = build_initialized_system_only_base();
    repo_state = BaseRepoState::INSTALLED_ONLY;
    repository_metadata_complete.reset();
  }
}
#endif

std::shared_ptr<libdnf5::Base>
BaseManager::build_initialized_system_only_base()
{
  return build_base_for_mode(RepoLoadMode::SYSTEM_ONLY, BaseRefreshMode::NORMAL, nullptr, {}).base;
}

void
BaseManager::ensure_base_initialized(GCancellable *cancellable)
{
  if (!base_ptr) {
    BuiltBase built = build_base_with_offline_fallback(BaseRefreshMode::NORMAL, cancellable);
    base_ptr = built.base;
    repo_state = built.repo_state;
    repository_metadata_complete.reset();
  }
}

#ifdef DNFUI_BUILD_TESTS
bool
BaseManager::has_cached_base_for_tests() const
{
  std::lock_guard<std::mutex> lock(base_mutex);
  return base_ptr != nullptr;
}

void
BaseManager::reset_for_tests()
{
  std::unique_lock<std::mutex> lock(base_mutex);
  base_ptr.reset();
  repository_metadata_complete.reset();
  generation.store(0, std::memory_order_relaxed);
}
#endif
