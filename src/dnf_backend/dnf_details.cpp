// SPDX-License-Identifier: MIT
// Read-only package details for the GTK details pane. These queries do not update the installed snapshot.
#include "dnf_backend/dnf_internal.hpp"

#include "dnf_backend/base_manager.hpp"
#include "debug_trace.hpp"
#include "i18n.hpp"

#include <algorithm>
#include <ctime>
#include <iomanip>
#include <set>
#include <sstream>
#include <string>
#include <utility>

#include <gio/gio.h>

#include <libdnf5/base/base.hpp>
#include <libdnf5/repo/repo.hpp>
#include <libdnf5/rpm/package_query.hpp>

using namespace dnf_backend_internal;

static std::string
format_package_size(unsigned long long size_bytes)
{
  char *formatted = g_format_size(size_bytes);
  std::string text = formatted ? formatted : _("Unknown");
  g_free(formatted);
  return text;
}

// Report reverse dependencies only between installed packages, based on matching required and provided capabilities.
static std::set<std::string>
collect_installed_reverse_dependency_nevras(libdnf5::Base &base,
                                            const libdnf5::rpm::Package &pkg,
                                            const libdnf5::rpm::ReldepList &provides)
{
  std::set<std::string> required_by_nevras;
  if (!pkg.is_installed()) {
    return required_by_nevras;
  }

  libdnf5::rpm::PackageQuery required_by(base);
  required_by.filter_installed();
  required_by.filter_requires(provides);

  const std::string package_nevra = pkg.get_nevra();
  for (const auto &dependent_pkg : required_by) {
    std::string dependent_nevra = dependent_pkg.get_nevra();
    if (dependent_nevra == package_nevra) {
      continue;
    }

    required_by_nevras.insert(std::move(dependent_nevra));
  }

  return required_by_nevras;
}

PackageInfoPresentation
dnf_backend_get_package_info_presentation(const std::string &pkg_nevra,
                                          PackageDetailsContext context,
                                          const PackageRow *upgrade_row_override,
                                          unsigned long long upgrade_download_size_override,
                                          GCancellable *cancellable)
{
  auto read = BaseManager::instance().acquire_read(cancellable);
  libdnf5::Base &base = read.base;

  std::optional<libdnf5::rpm::Package> installed_package;
  std::optional<libdnf5::rpm::Package> upgrade_baseline;
  PackageRow upgrade_row;
  bool have_upgrade = false;
  bool selected_installed_is_newest = true;
  unsigned long long download_size = 0;
  libdnf5::rpm::PackageQuery query(base);
  query.filter_nevra(pkg_nevra);

  if (query.empty()) {
    std::string message = dnfui_i18n_format(_("No details found for %s"), pkg_nevra.c_str());
    return { "", "", {}, "", std::move(message) };
  }

  const bool use_installed_context = context == PackageDetailsContext::INSTALLED_CONTEXT;
  libdnf5::rpm::PackageQuery best_candidate(query);
  // Prefer the installed copy of the selected NEVRA when showing installed context.
  if (use_installed_context) {
    libdnf5::rpm::PackageQuery installed_q(query);
    installed_q.filter_installed();
    if (!installed_q.empty()) {
      best_candidate = installed_q;
    }
  }
  best_candidate.filter_latest_evr();
  auto pkg = *best_candidate.begin();

  if (use_installed_context) {
    // Keep the selected installed version for display, but compare upgrades against the newest installed version.
    if (pkg.is_installed()) {
      installed_package = pkg;
    }

    // Use the newest installed version of the same name and architecture for available update rows.
    libdnf5::rpm::PackageQuery installed_by_name(base);
    installed_by_name.filter_name(pkg.get_name(), libdnf5::sack::QueryCmp::EQ);
    installed_by_name.filter_arch(pkg.get_arch());
    installed_by_name.filter_installed();
    for (const auto &installed_pkg : installed_by_name) {
      if (!upgrade_baseline || libdnf5::rpm::evrcmp(installed_pkg, *upgrade_baseline) > 0) {
        upgrade_baseline = installed_pkg;
      }
    }

    if (upgrade_baseline) {
      if (installed_package) {
        selected_installed_is_newest = libdnf5::rpm::evrcmp(pkg, *upgrade_baseline) >= 0;
      } else {
        installed_package = upgrade_baseline;
      }
    }
  }

  // NOTE: Only the newest installed version can show an upgrade. Prefer the supplied target over a local candidate.
  if (upgrade_baseline && selected_installed_is_newest && upgrade_row_override &&
      libdnf5::rpm::evrcmp(*upgrade_row_override, *upgrade_baseline) > 0) {
    upgrade_row = *upgrade_row_override;
    download_size = upgrade_download_size_override;
    // When size is missing, look up the exact target in its repository rather than substitute another version.
    if (download_size == 0 && !upgrade_row.nevra.empty() && !upgrade_row.repo.empty()) {
      libdnf5::rpm::PackageQuery upgrade_query(base);
      upgrade_query.filter_available();
      upgrade_query.filter_nevra(upgrade_row.nevra);
      upgrade_query.filter_repo_id(upgrade_row.repo);
      if (!upgrade_query.empty()) {
        download_size = (*upgrade_query.begin()).get_download_size();
      }
    }
    have_upgrade = true;
  } else if (upgrade_baseline && selected_installed_is_newest) {
    // Without a usable override, look for a newer local repository candidate for display.
    libdnf5::rpm::PackageQuery available_by_name(base);
    available_by_name.filter_name(upgrade_baseline->get_name(), libdnf5::sack::QueryCmp::EQ);
    available_by_name.filter_arch(upgrade_baseline->get_arch());
    available_by_name.filter_available();
    available_by_name.filter_latest_evr();

    for (const auto &available_pkg : available_by_name) {
      if (libdnf5::rpm::evrcmp(available_pkg, *upgrade_baseline) <= 0) {
        continue;
      }
      if (!have_upgrade || libdnf5::rpm::evrcmp(available_pkg, upgrade_row) > 0) {
        upgrade_row = make_package_row(available_pkg);
        download_size = available_pkg.get_download_size();
        have_upgrade = true;
      }
    }
  }

  // Use installed metadata consistently across lists, with available upgrade details shown separately.
  const bool show_installed_context = use_installed_context && installed_package.has_value();
  const auto &display_package = show_installed_context ? *installed_package : pkg;
  const std::string version = display_package.get_version();
  const std::string release = display_package.get_release();

  if (!display_package.is_installed()) {
    download_size = display_package.get_download_size();
  }

  std::vector<PackageInfoField> fields {
    { _("Package ID"), display_package.get_nevra() },
    { _("Version"), version },
    { _("Release"), release },
    { _("Arch"), display_package.get_arch() },
    { _("Repo"), display_package.get_repo_id() },
  };

  if (show_installed_context) {
    fields.push_back({ _("Installed From"), display_package.get_from_repo_id() });
  }

  fields.push_back({ _("Install Size"), format_package_size(display_package.get_install_size()) });

  if (show_installed_context) {
    const auto reason = package_install_reason_from_libdnf(display_package.get_reason());
    fields.push_back({ _("Install Reason"), dnf_backend_install_reason_to_string(reason) });
  }

  const auto install_time = display_package.get_install_time();
  if (install_time > 0) {
    const auto timestamp = static_cast<std::time_t>(install_time);
    std::tm local_time {};
    if (localtime_r(&timestamp, &local_time)) {
      std::ostringstream date;
      date << std::put_time(&local_time, "%Y-%m-%d %H:%M");
      fields.push_back({ _("Installed On"), date.str() });
    }
  }

  if (download_size > 0) {
    fields.push_back({ _("Download Size"), format_package_size(download_size) });
  }

  if (have_upgrade) {
    std::string installed_version = version;
    if (!version.empty() && !release.empty()) {
      installed_version += '-';
    }
    installed_version += release;
    fields.push_back({ _("Installed Version"), std::move(installed_version) });
    fields.push_back({ _("Upgradable Version"), upgrade_row.display_version() });
  }

  const std::string website = display_package.get_url();
  if (!website.empty()) {
    fields.push_back({ _("Project Website"), website, true });
  }
  const std::string license = display_package.get_license();
  if (!license.empty()) {
    fields.push_back({ _("License"), license });
  }
  const std::string source_rpm = display_package.get_sourcerpm();
  if (!source_rpm.empty()) {
    fields.push_back({ _("Source RPM"), source_rpm });
  }

  return {
    display_package.get_name(), display_package.get_summary(), std::move(fields), display_package.get_description(), ""
  };
}

// The caller must hold the Base read guard while using the selected package.
// Preserve an exact installed version, even when a newer version is installed alongside it.
// In installed context, prefer the newest installed version of the same name and architecture
// over an available version.
static std::optional<libdnf5::rpm::Package>
select_package_for_details(libdnf5::Base &base, const std::string &pkg_nevra, PackageDetailsContext context)
{
  libdnf5::rpm::PackageQuery query(base);
  query.filter_nevra(pkg_nevra);
  if (query.empty()) {
    return std::nullopt;
  }

  libdnf5::rpm::PackageQuery exact_installed(query);
  exact_installed.filter_installed();
  if (!exact_installed.empty()) {
    exact_installed.filter_latest_evr();
    return *exact_installed.begin();
  }

  query.filter_latest_evr();
  auto selected_pkg = *query.begin();
  if (context == PackageDetailsContext::INSTALLED_CONTEXT) {
    libdnf5::rpm::PackageQuery installed_by_name(base);
    installed_by_name.filter_name(selected_pkg.get_name(), libdnf5::sack::QueryCmp::EQ);
    installed_by_name.filter_arch(selected_pkg.get_arch());
    installed_by_name.filter_installed();
    if (!installed_by_name.empty()) {
      installed_by_name.filter_latest_evr();
      return *installed_by_name.begin();
    }
  }

  return selected_pkg;
}

std::optional<std::vector<std::string>>
dnf_backend_get_installed_package_files(const std::string &pkg_nevra,
                                        PackageDetailsContext context,
                                        GCancellable *cancellable)
{
  DNFUI_TRACE("Backend file list start nevra=%s", pkg_nevra.c_str());
  auto read = BaseManager::instance().acquire_read(cancellable);
  auto pkg = select_package_for_details(read.base, pkg_nevra, context);

  if (!pkg) {
    DNFUI_TRACE("Backend file list package not found nevra=%s", pkg_nevra.c_str());
    return std::nullopt;
  }

  if (!pkg->is_installed()) {
    DNFUI_TRACE("Backend file list not installed nevra=%s", pkg_nevra.c_str());
    return std::nullopt;
  }

  std::vector<std::string> paths = pkg->get_files();

  DNFUI_TRACE("Backend file list done nevra=%s total=%zu", pkg_nevra.c_str(), paths.size());
  return paths;
}

std::string
dnf_backend_get_package_deps(const std::string &pkg_nevra,
                             PackageDetailsContext context,
                             std::vector<PackageRequirementLink> *requirement_links,
                             std::vector<int> *heading_offsets,
                             GCancellable *cancellable)
{
  if (requirement_links) {
    requirement_links->clear();
  }
  if (heading_offsets) {
    heading_offsets->clear();
  }

  auto read = BaseManager::instance().acquire_read(cancellable);
  libdnf5::Base &base = read.base;
  auto selected_pkg = select_package_for_details(base, pkg_nevra, context);
  if (!selected_pkg) {
    return _("No dependency information found for this package.");
  }

  const auto &pkg = *selected_pkg;
  const auto provides = pkg.get_provides();
  std::set<std::string> required_by_nevras = collect_installed_reverse_dependency_nevras(base, pkg, provides);

  std::ostringstream out;

  // NOTE: GTK text buffer offsets count Unicode characters, not UTF-8 bytes.
  auto write_heading = [&](const char *title) {
    if (heading_offsets) {
      auto text = out.view();
      heading_offsets->push_back(text.empty() ? 0 : static_cast<int>(g_utf8_strlen(text.data(), text.size())));
    }
    out << title << ":\n";
  };

  auto list_field = [&](const char *title, const auto &items, std::vector<PackageRequirementLink> *links = nullptr) {
    write_heading(title);
    if (items.empty()) {
      out << "  " << _("(none)") << "\n\n";
      return;
    }
    int offset = 0;
    if (links) {
      const auto text = out.view();
      offset = static_cast<int>(g_utf8_strlen(text.data(), text.size()));
    }
    for (const auto &i : items) {
      std::string text = i.to_string();
      if (links) {
        int start = offset + 2;
        int end = start + static_cast<int>(g_utf8_strlen(text.c_str(), -1));
        // RPM satisfies rpmlib requirements internally, so they need no package search link.
        std::string name = i.get_name();
        if (!name.starts_with("rpmlib(")) {
          links->push_back({ start, end, text });
        }
        offset = end + 1;
      }
      out << "  " << text << "\n";
    }
    out << "\n";
  };

  list_field(_("Requires"), pkg.get_requires(), requirement_links);
  write_heading(_("Required By"));
  if (!pkg.is_installed()) {
    out << "  " << _("(installed packages only)") << "\n\n";
  } else if (required_by_nevras.empty()) {
    out << "  " << _("(none)") << "\n\n";
  } else {
    for (const auto &nevra : required_by_nevras) {
      out << "  " << nevra << "\n";
    }
    out << "\n";
  }
  list_field(_("Provides"), provides);
  list_field(_("Conflicts"), pkg.get_conflicts());
  list_field(_("Obsoletes"), pkg.get_obsoletes());

  return std::move(out).str();
}

// Changelog entries own their text and can be used after the Base is released.
static std::optional<std::vector<libdnf5::rpm::Changelog>>
read_repository_changelog(libdnf5::rpm::PackageQuery &query, bool restricted)
{
  if (query.empty()) {
    return std::nullopt;
  }

  if (restricted && query.size() != 1) {
    return std::nullopt;
  }

  query.filter_latest_evr();
  // A matching package may lack changelog metadata even when another repository has it.
  for (const auto &pkg : query) {
    auto entries = pkg.get_changelogs();
    if (!entries.empty()) {
      return entries;
    }
    // Missing repository metadata is not the same as a package with no changelog entries.
    if (restricted && pkg.get_repo()->get_metadata_path("other").empty()) {
      return std::nullopt;
    }
  }
  return std::vector<libdnf5::rpm::Changelog> {};
}

struct RepositoryChangelog {
  std::optional<std::vector<libdnf5::rpm::Changelog>> entries;
  bool from_system_cache;
};

static RepositoryChangelog
load_repository_changelog(const std::string &pkg_nevra, const std::string &repo_id, GCancellable *cancellable)
{
  std::string excluded_repo_id;
  {
    auto read = BaseManager::instance().acquire_changelog_read(cancellable, repo_id);
    libdnf5::rpm::PackageQuery query(*read.base);
    query.filter_nevra(pkg_nevra);
    auto entries = read_repository_changelog(query, read.repository_restricted);
    if (entries || !read.repository_restricted) {
      return { std::move(entries), read.from_system_cache };
    }

    // Do not retry a skipped repository. An empty repository also cannot supply the requested package.
    libdnf5::rpm::PackageQuery available(*read.base, libdnf5::rpm::PackageQuery::ExcludeFlags::IGNORE_EXCLUDES);
    available.filter_available();
    if (available.empty()) {
      excluded_repo_id = repo_id;
    }
  }

  // The selected repository may have lost the package or been skipped. Check the other enabled repositories.
  auto read = BaseManager::instance().acquire_changelog_read(cancellable, {}, excluded_repo_id);
  libdnf5::rpm::PackageQuery query(*read.base);
  query.filter_nevra(pkg_nevra);
  return { read_repository_changelog(query, false), read.from_system_cache };
}

static std::optional<std::vector<libdnf5::rpm::Changelog>>
load_changelog_entries(const std::string &pkg_nevra, GCancellable *cancellable)
{
  std::string repo_id;
  {
    auto read = BaseManager::instance().acquire_read(cancellable);
    libdnf5::rpm::PackageQuery query(read.base);

    query.filter_nevra(pkg_nevra);
    // A partial cache may not know about the requested package.
    if (query.empty() && read.repo_state != BaseRepoState::CACHED_METADATA) {
      return std::nullopt;
    }

    // Prefer the local rpmdb changelog for an exact installed match.
    libdnf5::rpm::PackageQuery exact_installed(query);
    exact_installed.filter_installed();

    if (!exact_installed.empty()) {
      exact_installed.filter_latest_evr();
      auto pkg = *exact_installed.begin();
      return pkg.get_changelogs();
    }

    // Cached metadata may be incomplete. Do not infer a unique repository from it or choose between duplicate NEVRAs.
    if (read.repo_state == BaseRepoState::LIVE_METADATA && query.size() == 1) {
      repo_id = (*query.begin()).get_repo_id();
    }
  }

  // IMPORTANT: Release the normal Base lock before loading the temporary changelog Base.
  auto changelog = load_repository_changelog(pkg_nevra, repo_id, cancellable);
  if (!changelog.from_system_cache || (changelog.entries && !changelog.entries->empty())) {
    return std::move(changelog.entries);
  }

  // The system cache may have package metadata but no changelog for this version.
  // Its temporary Base is already gone, so the two cache loads do not overlap.
  if (auto read = BaseManager::instance().acquire_configured_changelog_cache(cancellable)) {
    libdnf5::rpm::PackageQuery query(*read->base);
    query.filter_nevra(pkg_nevra);
    if (auto cached_entries = read_repository_changelog(query, false)) {
      return cached_entries;
    }
  }
  return std::move(changelog.entries);
}

std::string
dnf_backend_get_package_changelog(const std::string &pkg_nevra, GCancellable *cancellable)
{
  auto entries = load_changelog_entries(pkg_nevra, cancellable);
  if (g_cancellable_is_cancelled(cancellable)) {
    throw BaseOperationCancelled("Changelog query was cancelled.");
  }
  if (!entries) {
    return _("No changelog available.");
  }
  if (entries->empty()) {
    return _("No changelog entries found.");
  }

  std::sort(entries->begin(), entries->end(), [](const auto &left, const auto &right) {
    return left.get_timestamp() > right.get_timestamp();
  });

  std::ostringstream out;
  for (const auto &entry : *entries) {
    std::time_t ts = static_cast<std::time_t>(entry.get_timestamp());
    std::tm tm_buf {};
    localtime_r(&ts, &tm_buf);

    out << _("Date") << ": " << std::put_time(&tm_buf, "%Y-%m-%d") << "\n"
        << _("Author") << ": " << entry.get_author() << "\n"
        << entry.get_text() << "\n\n";
  }

  return std::move(out).str();
}
