// SPDX-License-Identifier: MIT
// Package information, dependencies, and file-list tests
#include <catch2/catch_test_macros.hpp>

#include "dnf_backend/dnf_backend.hpp"
#include "dnf_backend/dnf_internal.hpp"
#include "ui/package_query/package_query_state.hpp"
#include "test_utils.hpp"

#include <libdnf5/repo/repo.hpp>
#include <libdnf5/repo/repo_query.hpp>
#include <libdnf5/repo/repo_sack.hpp>
#include <libdnf5/rpm/package_query.hpp>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

// Use the package sack directly; details tests do not need a full annotated installed list.
bool
find_update_pair(PackageRow &installed_out, PackageRow &update_out)
{
  auto read = BaseManager::instance().acquire_read();
  libdnf5::rpm::PackageQuery updates(read.base);
  updates.filter_upgrades();
  updates.filter_latest_evr();

  for (const auto &candidate : updates) {
    libdnf5::rpm::PackageQuery installed(read.base);
    installed.filter_installed();
    installed.filter_name(candidate.get_name(), libdnf5::sack::QueryCmp::EQ);
    installed.filter_arch(candidate.get_arch());
    installed.filter_latest_evr();
    if (installed.empty()) {
      continue;
    }

    const auto current = *installed.begin();
    if (libdnf5::rpm::evrcmp(candidate, current) <= 0) {
      continue;
    }

    installed_out = dnf_backend_internal::make_package_row(current);
    update_out = dnf_backend_internal::make_package_row(candidate);
    return true;
  }
  return false;
}

enum class ParallelVersionPair {
  ANY,
  DIFFERENT_FILES,
};

bool
have_same_file_paths(const libdnf5::rpm::Package &left, const libdnf5::rpm::Package &right)
{
  auto left_paths = left.get_files();
  auto right_paths = right.get_files();
  std::ranges::sort(left_paths);
  std::ranges::sort(right_paths);
  return left_paths == right_paths;
}

bool
find_parallel_installed_versions(PackageRow &older_out,
                                 PackageRow &newer_out,
                                 ParallelVersionPair requirement = ParallelVersionPair::ANY)
{
  auto read = BaseManager::instance().acquire_read();
  libdnf5::rpm::PackageQuery installed(read.base);
  installed.filter_duplicates();

  std::map<std::pair<std::string, std::string>, std::vector<libdnf5::rpm::Package>> seen_versions;
  for (const auto &pkg : installed) {
    auto &same_package = seen_versions[{ pkg.get_name(), pkg.get_arch() }];
    for (const auto &previous : same_package) {
      // Ignore duplicate records for the same version.
      const int comparison = libdnf5::rpm::evrcmp(pkg, previous);
      if (comparison == 0) {
        continue;
      }

      if (requirement == ParallelVersionPair::DIFFERENT_FILES && have_same_file_paths(pkg, previous)) {
        continue;
      }

      older_out = dnf_backend_internal::make_package_row(comparison < 0 ? pkg : previous);
      newer_out = dnf_backend_internal::make_package_row(comparison < 0 ? previous : pkg);
      return true;
    }
    same_package.push_back(pkg);
  }
  return false;
}

std::optional<std::string>
info_field_value(const PackageInfoPresentation &info, const std::string &label)
{
  for (const auto &field : info.fields) {
    if (field.label == label) {
      return field.value;
    }
  }

  return std::nullopt;
}

} // namespace

TEST_CASE("Invalid NEVRA returns friendly message")
{
  auto info = dnf_backend_get_package_info_presentation("invalid-0-0.x86_64", PackageDetailsContext::INSTALLED_CONTEXT);

  REQUIRE(info.not_found_message == "No details found for invalid-0-0.x86_64");
  REQUIRE(info.name.empty());
  REQUIRE(info.summary.empty());
  REQUIRE(info.description.empty());
  REQUIRE(info.fields.empty());
}

TEST_CASE_METHOD(ProviderRepositoryFixture, "Available changelog retains entries after releasing the temporary Base")
{
  auto results = dnf_backend_search_package_rows_interruptible(
      "dnfui-filelists-fixture", backend_search_options(false, true), nullptr);
  REQUIRE(results.size() == 1);

  auto &manager = BaseManager::instance();
  const auto generation = manager.current_generation();
  REQUIRE(manager.has_cached_base_for_tests());
  const std::string changelog = dnf_backend_get_package_changelog(results.front().nevra);
  REQUIRE(manager.has_cached_base_for_tests());
  REQUIRE(manager.current_generation() == generation);
  const size_t newer = changelog.find("Author: Newer author\nNewer entry\n\n");
  const size_t older = changelog.find("Author: Older author\nOlder entry\n\n");
  REQUIRE(newer != std::string::npos);
  REQUIRE(older != std::string::npos);
  REQUIRE(newer < older);
  REQUIRE(dnf_backend_get_package_changelog("invalid-0-0.x86_64") == "No changelog available.");
}

TEST_CASE_METHOD(ProviderRepositoryFixture, "Available changelog skips unrelated repository loads")
{
  // The extra repository contains the same package but excludes it from ordinary queries.
  std::ofstream config(repo_dir.path / "unrelated.repo");
  config << "[dnfui-unrelated]\nname=Unrelated repository\nbaseurl=" << repo_url
         << "\nenabled=1\nskip_if_unavailable=1\nexcludepkgs=dnfui-filelists-fixture\n";
  config.close();
  REQUIRE(config.good());

  auto results = dnf_backend_search_package_rows_interruptible(
      "dnfui-filelists-fixture", backend_search_options(false, true), nullptr);
  REQUIRE(results.size() == 1);
  REQUIRE(results.front().repo == "dnfui-filelists-cache-test");

  std::filesystem::path unrelated_cache;
  {
    auto read = BaseManager::instance().acquire_read();
    REQUIRE(read.repo_state == BaseRepoState::LIVE_METADATA);
    libdnf5::repo::RepoQuery repositories(read.base);
    repositories.filter_id("dnfui-unrelated");
    REQUIRE(repositories.size() == 1);
    unrelated_cache = (*repositories.begin())->get_cachedir();
    libdnf5::rpm::PackageQuery packages(read.base);
    packages.filter_nevra(results.front().nevra);
    REQUIRE(packages.size() == 1);
  }

  REQUIRE(std::filesystem::is_directory(unrelated_cache));
  std::filesystem::remove_all(unrelated_cache);
  REQUIRE_FALSE(std::filesystem::exists(unrelated_cache));

  const std::string changelog = dnf_backend_get_package_changelog(results.front().nevra);
  REQUIRE(changelog.find("Newer entry") != std::string::npos);
  REQUIRE_FALSE(std::filesystem::exists(unrelated_cache));
}

TEST_CASE_METHOD(ProviderRepositoryFixture, "Available changelog does not restrict incomplete normal metadata")
{
  TemporaryTestDirectory source_dir;
  const auto source = source_dir.path / "repo";
  std::ofstream config(repo_dir.path / "skipped.repo");
  config << "[dnfui-skipped]\nname=Skipped repository\nbaseurl=file://" << source.string()
         << "\nenabled=1\nskip_if_unavailable=1\n";
  config.close();
  REQUIRE(config.good());

  auto results = dnf_backend_search_package_rows_interruptible(
      "dnfui-filelists-fixture", backend_search_options(false, true), nullptr);
  REQUIRE(results.size() == 1);
  std::filesystem::path skipped_cache;
  {
    auto read = BaseManager::instance().acquire_read();
    REQUIRE(read.repo_state == BaseRepoState::LIVE_METADATA);
    libdnf5::repo::RepoQuery repositories(read.base);
    repositories.filter_id("dnfui-skipped");
    REQUIRE(repositories.size() == 1);
    skipped_cache = (*repositories.begin())->get_cachedir();
    libdnf5::rpm::PackageQuery packages(read.base);
    packages.filter_nevra(results.front().nevra);
    REQUIRE(packages.size() == 1);
  }
  const auto repomd = skipped_cache / "repodata" / "repomd.xml";
  REQUIRE_FALSE(std::filesystem::exists(repomd));

  // Make the previously skipped repository available without rebuilding the normal Base.
  std::filesystem::copy(DNFUI_TEST_PROVIDER_REPO, source, std::filesystem::copy_options::recursive);
  const std::string changelog = dnf_backend_get_package_changelog(results.front().nevra);
  REQUIRE(changelog.find("Newer entry") != std::string::npos);
  REQUIRE(std::filesystem::is_regular_file(repomd));
}

TEST_CASE_METHOD(ProviderRepositoryFixture,
                 "Available changelog falls back when the original repository is unavailable")
{
  // Use only repositories defined in the test configuration.
  ScopedEnvVar no_fixture_repo("DNFUI_TEST_PROVIDER_REPO_URL", "");
  TemporaryTestDirectory source_dir;
  const auto source = source_dir.path / "repo";
  std::filesystem::copy(DNFUI_TEST_PROVIDER_REPO, source, std::filesystem::copy_options::recursive);
  const auto config_path = repo_dir.path / "changelog.repo";
  {
    std::ofstream config(config_path);
    config << "[dnfui-original]\nname=Original repository\nbaseurl=file://" << source.string()
           << "\nenabled=1\nskip_if_unavailable=1\n";
    config.close();
    REQUIRE(config.good());
  }

  auto results = dnf_backend_search_package_rows_interruptible(
      "dnfui-filelists-fixture", backend_search_options(false, true), nullptr);
  REQUIRE(results.size() == 1);
  REQUIRE(results.front().repo == "dnfui-original");
  std::filesystem::path original_cache;
  {
    auto read = BaseManager::instance().acquire_read();
    REQUIRE(read.repo_state == BaseRepoState::LIVE_METADATA);
    libdnf5::rpm::PackageQuery packages(read.base);
    packages.filter_nevra(results.front().nevra);
    REQUIRE(packages.size() == 1);
    original_cache = (*packages.begin()).get_repo()->get_cachedir();
  }

  SECTION("Original repository removed from the configuration")
  {
    std::ofstream config(config_path);
    config << "[dnfui-replacement]\nname=Replacement repository\nbaseurl=" << repo_url << "\nenabled=1\n";
    config.close();
    REQUIRE(config.good());
  }

  SECTION("Original repository is still enabled but unavailable")
  {
    // Keep the normal Base alive while removing its repository source and cached metadata.
    REQUIRE(std::filesystem::is_directory(original_cache));
    std::filesystem::remove_all(original_cache);
    std::filesystem::remove_all(source);
    REQUIRE_FALSE(std::filesystem::exists(original_cache));
    REQUIRE_FALSE(std::filesystem::exists(source));

    std::ofstream config(config_path, std::ios::app);
    config << "[dnfui-replacement]\nname=Replacement repository\nbaseurl=" << repo_url << "\nenabled=1\n";
    config.close();
    REQUIRE(config.good());
  }

  const std::string changelog = dnf_backend_get_package_changelog(results.front().nevra);
  REQUIRE(changelog.find("Newer entry") != std::string::npos);
  REQUIRE(changelog.find("Older entry") != std::string::npos);
}

TEST_CASE_METHOD(ProviderRepositoryFixture,
                 "Available changelog falls back when the original repository lacks changelogs")
{
  const std::string nevra = "dnfui-filelists-fixture-1-1.noarch";
  auto &manager = BaseManager::instance();
  std::filesystem::path replacement_cache;
  {
    auto read = manager.acquire_changelog_read(nullptr);
    libdnf5::rpm::PackageQuery packages(*read.base);
    packages.filter_nevra(nevra);
    REQUIRE(packages.size() == 1);
    auto pkg = *packages.begin();
    REQUIRE(pkg.get_changelogs().size() == 2);
    replacement_cache = pkg.get_repo()->get_cachedir();
  }

  TemporaryTestDirectory source_dir;
  const auto source = source_dir.path / "repo";
  std::filesystem::copy(DNFUI_TEST_PROVIDER_REPO, source, std::filesystem::copy_options::recursive);

  // Remove only the changelog metadata from the repository index.
  const auto repomd = source / "repodata" / "repomd.xml";
  std::ifstream input(repomd);
  REQUIRE(input.good());
  std::string metadata { std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>() };
  input.close();
  const auto other_start = metadata.find("<data type=\"other\">");
  REQUIRE(other_start != std::string::npos);
  const std::string end_tag = "</data>";
  const auto other_end = metadata.find(end_tag, other_start);
  REQUIRE(other_end != std::string::npos);
  metadata.erase(other_start, other_end - other_start + end_tag.size());
  std::ofstream output(repomd);
  output << metadata;
  output.close();
  REQUIRE(output.good());

  std::ofstream config(repo_dir.path / "changelog.repo");
  config << "[dnfui-a-original]\nname=Original repository\nbaseurl=file://" << source.string()
         << "\nenabled=1\nskip_if_unavailable=1\n";
  config.close();
  REQUIRE(config.good());

  bool offline = false;

  SECTION("Only the original repository contains the package in the normal Base")
  {
    std::filesystem::path original_cache;
    {
      // Only the original repository should be visible in the cached normal Base.
      ScopedEnvVar no_fixture_repo("DNFUI_TEST_PROVIDER_REPO_URL", "");
      auto read = manager.acquire_read();
      REQUIRE(read.repo_state == BaseRepoState::LIVE_METADATA);
      libdnf5::rpm::PackageQuery packages(read.base);
      packages.filter_nevra(nevra);
      REQUIRE(packages.size() == 1);
      auto pkg = *packages.begin();
      REQUIRE(pkg.get_repo_id() == "dnfui-a-original");
      original_cache = pkg.get_repo()->get_cachedir();
    }

    // Leave only the repository with changelogs cached before the lookup.
    REQUIRE(std::filesystem::is_directory(original_cache));
    std::filesystem::remove_all(original_cache);
    REQUIRE_FALSE(std::filesystem::exists(original_cache));
    REQUIRE(std::filesystem::is_directory(replacement_cache));
  }

  SECTION("Only the original repository is in the normal Base and its changelog is empty")
  {
    // The metadata file is present and valid but contains no changelog entries.
    const std::string empty_other =
        R"(<otherdata xmlns="http://linux.duke.edu/metadata/other" packages="0"></otherdata>)";
    std::ofstream other(source / "repodata" / "other.xml");
    other << empty_other;
    other.close();
    REQUIRE(other.good());

    g_autofree char *checksum = g_compute_checksum_for_string(G_CHECKSUM_SHA256, empty_other.c_str(), -1);
    REQUIRE(checksum != nullptr);
    std::ofstream index(repomd);
    index << metadata.substr(0, other_start) << "<data type=\"other\">"
          << "<checksum type=\"sha256\">" << checksum << "</checksum>"
          << "<location href=\"repodata/other.xml\"/>"
          << "<size>" << empty_other.size() << "</size></data>" << metadata.substr(other_start);
    index.close();
    REQUIRE(index.good());

    // Make the second repository visible only after the normal Base has been loaded.
    {
      ScopedEnvVar no_fixture_repo("DNFUI_TEST_PROVIDER_REPO_URL", "");
      auto read = manager.acquire_read();
      REQUIRE(read.repo_state == BaseRepoState::LIVE_METADATA);
      libdnf5::rpm::PackageQuery packages(read.base);
      packages.filter_nevra(nevra);
      REQUIRE(packages.size() == 1);
      REQUIRE((*packages.begin()).get_repo_id() == "dnfui-a-original");
    }
    {
      auto read = manager.acquire_changelog_read(nullptr, "dnfui-a-original");
      REQUIRE(read.repository_restricted);
      libdnf5::rpm::PackageQuery packages(*read.base);
      packages.filter_nevra(nevra);
      REQUIRE(packages.size() == 1);
      auto pkg = *packages.begin();
      REQUIRE_FALSE(pkg.get_repo()->get_metadata_path("other").empty());
      REQUIRE(pkg.get_changelogs().empty());
    }
  }

  SECTION("Both repositories contain the package in the normal Base")
  {
    {
      auto read = manager.acquire_read();
      REQUIRE(read.repo_state == BaseRepoState::LIVE_METADATA);
      libdnf5::rpm::PackageQuery packages(read.base);
      packages.filter_nevra(nevra);
      REQUIRE(packages.size() == 2);
    }

    // Equal package versions can arrive in either repository order.
    auto read = manager.acquire_changelog_read(nullptr);
    REQUIRE_FALSE(read.repository_restricted);
    libdnf5::rpm::PackageQuery packages(*read.base);
    packages.filter_nevra(nevra);
    packages.filter_latest_evr();
    REQUIRE(packages.size() == 2);
    std::map<std::string, std::size_t> changelog_counts;
    for (const auto &pkg : packages) {
      changelog_counts.emplace(pkg.get_repo_id(), pkg.get_changelogs().size());
    }
    const std::map<std::string, std::size_t> expected = { { "dnfui-a-original", 0 },
                                                          { "dnfui-filelists-cache-test", 2 } };
    REQUIRE(changelog_counts == expected);
  }

  SECTION("Only the configured cache contains changelog entries")
  {
    libdnf5::Base base;
    base.load_config();
    base.get_config().get_plugins_option().set(false);
    base.get_config().get_cachedir_option().set(system_cache_dir.path.string());
    base.setup();
    auto repo_sack = base.get_repo_sack();
    auto repo = repo_sack->create_repo("dnfui-a-original");
    repo->get_config().get_baseurl_option().set(std::vector<std::string> { "file://" + source.string() });
    repo_sack->load_repos(libdnf5::repo::Repo::Type::AVAILABLE);
    REQUIRE_FALSE(repo->get_metadata_path("primary").empty());
    REQUIRE(repo->get_metadata_path("other").empty());
    offline = true;
  }

  ScopedEnvVar live_load_failure("DNFUI_TEST_FORCE_FULL_REPO_LOAD_FAILURE", offline ? "1" : "0");
  const std::string changelog = dnf_backend_get_package_changelog(nevra);
  REQUIRE(changelog.find("Newer entry") != std::string::npos);
  REQUIRE(changelog.find("Older entry") != std::string::npos);
}

TEST_CASE("Installed changelog matches local rpmdb metadata")
{
  reset_backend_globals();

  std::string nevra;
  std::vector<libdnf5::rpm::Changelog> entries;
  {
    auto read = BaseManager::instance().acquire_read();
    libdnf5::rpm::PackageQuery installed(read.base);
    installed.filter_installed();
    REQUIRE_FALSE(installed.empty());
    for (const auto &pkg : installed) {
      auto changelogs = pkg.get_changelogs();
      if (!changelogs.empty()) {
        nevra = pkg.get_nevra();
        entries = std::move(changelogs);
        break;
      }
    }
  }

  if (nevra.empty()) {
    SKIP("The installed packages have no changelog entries.");
  }

  const std::string changelog = dnf_backend_get_package_changelog(nevra);
  for (const auto &entry : entries) {
    REQUIRE(changelog.find("Author: " + entry.get_author() + "\n" + entry.get_text() + "\n\n") != std::string::npos);
  }
}

TEST_CASE("Package info formatting contains expected fields")
{
  reset_backend_globals();

  auto results = dnf_backend_get_installed_package_rows_interruptible(nullptr);
  REQUIRE(!results.empty());

  // Read the original repository and installation time directly from the rpmdb for comparison.
  std::string installed_from_repo;
  std::string installed_on;
  std::string summary;
  std::string description;
  {
    auto read = BaseManager::instance().acquire_read();
    libdnf5::rpm::PackageQuery installed(read.base);
    installed.filter_installed();
    installed.filter_nevra(results.front().nevra);
    REQUIRE(!installed.empty());
    const auto package = *installed.begin();
    installed_from_repo = package.get_from_repo_id();
    summary = package.get_summary();
    description = package.get_description();
    if (const auto timestamp = package.get_install_time(); timestamp > 0) {
      GDateTime *date = g_date_time_new_from_unix_local(static_cast<gint64>(timestamp));
      REQUIRE(date != nullptr);
      char *text = g_date_time_format(date, "%Y-%m-%d %H:%M");
      installed_on = text;
      g_free(text);
      g_date_time_unref(date);
    }
  }

  auto presentation =
      dnf_backend_get_package_info_presentation(results.front().nevra, PackageDetailsContext::INSTALLED_CONTEXT);
  REQUIRE(presentation.name == results.front().name);
  REQUIRE(presentation.summary == summary);
  REQUIRE(presentation.description == description);
  REQUIRE(presentation.not_found_message.empty());
  REQUIRE_FALSE(presentation.fields.empty());
  REQUIRE(presentation.fields.front().label == "Package ID");
  REQUIRE(presentation.fields.front().value == results.front().nevra);
  REQUIRE(info_field_value(presentation, "Version") == results.front().version);
  REQUIRE(info_field_value(presentation, "Release") == results.front().release);
  REQUIRE(info_field_value(presentation, "Arch") == results.front().arch);
  REQUIRE(info_field_value(presentation, "Repo") == results.front().repo);
  REQUIRE(info_field_value(presentation, "Installed From") == installed_from_repo);
  REQUIRE(results.front().install_size.has_value());
  char *install_size = g_format_size(*results.front().install_size);
  REQUIRE(install_size != nullptr);
  const std::string expected_install_size = install_size;
  g_free(install_size);
  REQUIRE(info_field_value(presentation, "Install Size") == expected_install_size);
  REQUIRE(info_field_value(presentation, "Install Reason") ==
          dnf_backend_install_reason_to_string(results.front().install_reason));
  if (installed_on.empty()) {
    REQUIRE_FALSE(info_field_value(presentation, "Installed On").has_value());
  } else {
    REQUIRE(info_field_value(presentation, "Installed On") == installed_on);
  }
  REQUIRE_FALSE(info_field_value(presentation, "Description").has_value());
}

// The supplied upgrade target must take precedence over locally discovered repository candidates.
TEST_CASE("Package info formatting can use explicit upgrade details")
{
  reset_backend_globals();

  auto installed_rows = dnf_backend_get_installed_package_rows_interruptible(nullptr);
  REQUIRE(!installed_rows.empty());

  PackageRow installed_row = installed_rows.front();
  PackageRow daemon_target = installed_row;
  daemon_target.version = "999.0";
  daemon_target.release = "1.test";
  daemon_target.nevra = daemon_target.name + "-999.0-1.test." + daemon_target.arch;
  daemon_target.repo = "daemon-test";

  auto info = dnf_backend_get_package_info_presentation(
      installed_row.nevra, PackageDetailsContext::INSTALLED_CONTEXT, &daemon_target);

  REQUIRE(info_field_value(info, "Package ID") == installed_row.nevra);
  REQUIRE(info_field_value(info, "Installed Version") == installed_row.display_version());
  REQUIRE(info_field_value(info, "Upgradable Version") == daemon_target.display_version());
  // Do not display a download size from another version when the exact target metadata is missing.
  REQUIRE_FALSE(info_field_value(info, "Download Size").has_value());

  const auto with_size = dnf_backend_get_package_info_presentation(
      installed_row.nevra, PackageDetailsContext::INSTALLED_CONTEXT, &daemon_target, 3200000);
  char *download_size = g_format_size(3200000);
  const std::string expected_size = download_size;
  g_free(download_size);
  REQUIRE(info_field_value(with_size, "Download Size") == expected_size);
}

TEST_CASE_METHOD(ProviderRepositoryFixture, "Available package details include RPM metadata and download size")
{
  auto results = dnf_backend_search_package_rows_interruptible(
      "dnfui-filelists-fixture", backend_search_options(false, true), nullptr);
  REQUIRE(results.size() == 1);

  const auto info =
      dnf_backend_get_package_info_presentation(results.front().nevra, PackageDetailsContext::SELECTED_VERSION);
  bool found_website = false;
  for (const auto &field : info.fields) {
    if (field.label == "Project Website") {
      REQUIRE(field.is_website);
      REQUIRE(field.value == "https://example.invalid/");
      found_website = true;
    } else {
      REQUIRE_FALSE(field.is_website);
    }
  }
  REQUIRE(found_website);
  REQUIRE(info_field_value(info, "Download Size") == "1 byte");
  REQUIRE(info_field_value(info, "Install Size") == "1 byte");
  REQUIRE_FALSE(info_field_value(info, "Install Reason").has_value());
  REQUIRE_FALSE(info_field_value(info, "Installed From").has_value());
  REQUIRE(info_field_value(info, "License") == "MIT");
  REQUIRE(info_field_value(info, "Source RPM") == "dnfui-filelists-fixture-1-1.src.rpm");
  REQUIRE_FALSE(info_field_value(info, "Installed On").has_value());
  REQUIRE(info.not_found_message.empty());
}

// Selected-version mode must show the selected update rather than substitute the installed version.
TEST_CASE("Package info selected-version mode uses selected package metadata")
{
  reset_backend_globals();

  PackageRow installed_row;
  PackageRow update_row;
  if (!find_update_pair(installed_row, update_row)) {
    SKIP("No installed package with a newer repo candidate in the test environment.");
  }

  auto info = dnf_backend_get_package_info_presentation(update_row.nevra, PackageDetailsContext::SELECTED_VERSION);

  REQUIRE(info_field_value(info, "Package ID") == update_row.nevra);
  REQUIRE(info_field_value(info, "Package ID") != installed_row.nevra);
  REQUIRE_FALSE(info_field_value(info, "Installed Version").has_value());
  REQUIRE_FALSE(info_field_value(info, "Upgradable Version").has_value());

  const auto installed_info =
      dnf_backend_get_package_info_presentation(update_row.nevra, PackageDetailsContext::INSTALLED_CONTEXT);
  REQUIRE(info_field_value(installed_info, "Package ID") == installed_row.nevra);
  REQUIRE(info_field_value(installed_info, "Installed Version") == installed_row.display_version());
  REQUIRE(info_field_value(installed_info, "Upgradable Version") == update_row.display_version());
}

// Selecting an older parallel installed version must not show the newest installed version or its update.
TEST_CASE("Package info installed context keeps exact installed version")
{
  reset_backend_globals();

  PackageRow older_row;
  PackageRow newer_row;
  if (!find_parallel_installed_versions(older_row, newer_row)) {
    SKIP("No parallel installed package versions in the test environment.");
  }

  auto info = dnf_backend_get_package_info_presentation(older_row.nevra, PackageDetailsContext::INSTALLED_CONTEXT);

  REQUIRE(info_field_value(info, "Package ID") == older_row.nevra);
  REQUIRE(info_field_value(info, "Package ID") != newer_row.nevra);
  REQUIRE_FALSE(info_field_value(info, "Upgradable Version").has_value());

  PackageRow daemon_target = newer_row;
  daemon_target.version += ".1";
  const auto with_override = dnf_backend_get_package_info_presentation(
      older_row.nevra, PackageDetailsContext::INSTALLED_CONTEXT, &daemon_target);
  REQUIRE(info_field_value(with_override, "Package ID") == older_row.nevra);
  REQUIRE_FALSE(info_field_value(with_override, "Upgradable Version").has_value());
}

TEST_CASE("Dependency info contains expected section headers")
{
  reset_backend_globals();

  auto results = dnf_backend_search_package_rows_interruptible("bash", backend_search_options(false, false), nullptr);
  REQUIRE(!results.empty());

  auto deps = dnf_backend_get_package_deps(results.front().nevra, PackageDetailsContext::INSTALLED_CONTEXT);

  REQUIRE(deps.find("Requires:") != std::string::npos);
  REQUIRE(deps.find("Required By:") != std::string::npos);
  REQUIRE(deps.find("Provides:") != std::string::npos);
  REQUIRE(deps.find("Conflicts:") != std::string::npos);
  REQUIRE(deps.find("Obsoletes:") != std::string::npos);
}

// Absolute file requirements need a file ownership search rather than a capability search.
TEST_CASE("Requirement links choose the correct search mode")
{
  REQUIRE(package_query_mode_for_requirement("/usr/share/dnfui-review/file-2") == DnfBackendSearchMode::FILES);
  REQUIRE(package_query_mode_for_requirement("pkgconfig(openssl)") == DnfBackendSearchMode::PROVIDES);
  REQUIRE(package_query_mode_for_requirement("example >= 1") == DnfBackendSearchMode::PROVIDES);
}

TEST_CASE_METHOD(ProviderRepositoryFixture, "Requirement links cover displayed Requires entries")
{
  reset_backend_globals();

  auto results = dnf_backend_search_package_rows_interruptible(
      "dnfui-filelists-fixture", backend_search_options(false, true), nullptr);
  REQUIRE(!results.empty());

  std::vector<PackageRequirementLink> links;
  std::vector<int> heading_offsets;
  std::string details = dnf_backend_get_package_deps(
      results.front().nevra, PackageDetailsContext::SELECTED_VERSION, &links, &heading_offsets);
  // GTK uses character offsets rather than byte offsets for headings and links.
  const std::vector<std::string> headings = { "Requires:", "Required By:", "Provides:", "Conflicts:", "Obsoletes:" };
  REQUIRE(heading_offsets.size() == headings.size());
  for (size_t i = 0; i < headings.size(); ++i) {
    const char *heading = g_utf8_offset_to_pointer(details.c_str(), heading_offsets[i]);
    REQUIRE(std::string(heading, headings[i].size()) == headings[i]);
    REQUIRE(heading[headings[i].size()] == '\n');
  }
  REQUIRE(details == dnf_backend_get_package_deps(results.front().nevra, PackageDetailsContext::SELECTED_VERSION));
  REQUIRE(details.find("  dnfui-link-capability\n") != std::string::npos);
  // RPM satisfies rpmlib requirements internally. Display them without a package search link.
  REQUIRE(details.find("  rpmlib(CompressedFileNames) <= 3.0.4-1\n") != std::string::npos);
  REQUIRE(links.size() == 1);
  size_t requires_end = details.find("\n\n");
  REQUIRE(requires_end != std::string::npos);
  int requires_end_offset = static_cast<int>(g_utf8_strlen(details.c_str(), requires_end));

  const auto &link = links.front();
  REQUIRE(link.requirement == "dnfui-link-capability");
  REQUIRE(link.start >= 0);
  REQUIRE(link.end > link.start);
  REQUIRE(link.end <= requires_end_offset);
  const char *start = g_utf8_offset_to_pointer(details.c_str(), link.start);
  const char *end = g_utf8_offset_to_pointer(details.c_str(), link.end);
  REQUIRE(std::string(start, end) == link.requirement);

  std::vector<int> headings_only;
  REQUIRE(details ==
          dnf_backend_get_package_deps(
              results.front().nevra, PackageDetailsContext::SELECTED_VERSION, nullptr, &headings_only));
  REQUIRE(headings_only == heading_offsets);

  std::vector<PackageRequirementLink> links_only;
  REQUIRE(details ==
          dnf_backend_get_package_deps(results.front().nevra, PackageDetailsContext::SELECTED_VERSION, &links_only));
  REQUIRE(links_only.size() == links.size());
  REQUIRE(links_only.front().start == link.start);
  REQUIRE(links_only.front().end == link.end);
  REQUIRE(links_only.front().requirement == link.requirement);

  // A failed lookup must clear offsets left by the previous package.
  dnf_backend_get_package_deps("invalid-0-0.x86_64", PackageDetailsContext::SELECTED_VERSION, &links, &heading_offsets);
  REQUIRE(links.empty());
  REQUIRE(heading_offsets.empty());
}

TEST_CASE("Dependency info uses installed package for update rows")
{
  reset_backend_globals();

  PackageRow installed_row;
  PackageRow update_row;
  if (!find_update_pair(installed_row, update_row)) {
    SKIP("No installed package with a newer repo candidate in the test environment.");
  }

  auto installed_deps = dnf_backend_get_package_deps(installed_row.nevra, PackageDetailsContext::INSTALLED_CONTEXT);
  auto upgrade_deps = dnf_backend_get_package_deps(update_row.nevra, PackageDetailsContext::INSTALLED_CONTEXT);

  REQUIRE(upgrade_deps == installed_deps);
  REQUIRE(upgrade_deps.find("(installed packages only)") == std::string::npos);

  auto selected_deps = dnf_backend_get_package_deps(update_row.nevra, PackageDetailsContext::SELECTED_VERSION);
  REQUIRE(selected_deps.find("(installed packages only)") != std::string::npos);
}

TEST_CASE_METHOD(ProviderRepositoryFixture, "File list is unavailable for missing and uninstalled packages")
{
  REQUIRE_FALSE(dnf_backend_get_installed_package_files("invalid-0-0.x86_64", PackageDetailsContext::INSTALLED_CONTEXT)
                    .has_value());

  auto rows = dnf_backend_search_package_rows_interruptible(
      "dnfui-filelists-fixture", backend_search_options(false, false), nullptr);
  REQUIRE_FALSE(rows.empty());
  REQUIRE_FALSE(
      dnf_backend_get_installed_package_files(rows.front().nevra, PackageDetailsContext::SELECTED_VERSION).has_value());
  REQUIRE_FALSE(dnf_backend_get_installed_package_files(rows.front().nevra, PackageDetailsContext::INSTALLED_CONTEXT)
                    .has_value());
}

TEST_CASE("Installed file list provides all individual paths")
{
  reset_backend_globals();

  auto installed_rows = dnf_backend_get_installed_package_rows_interruptible(nullptr);
  REQUIRE(!installed_rows.empty());

  auto file_paths =
      dnf_backend_get_installed_package_files(installed_rows.front().nevra, PackageDetailsContext::INSTALLED_CONTEXT);
  REQUIRE(file_paths.has_value());

  auto read = BaseManager::instance().acquire_read();
  libdnf5::rpm::PackageQuery installed(read.base);
  installed.filter_installed();
  installed.filter_nevra(installed_rows.front().nevra);
  REQUIRE_FALSE(installed.empty());
  // Compare whole paths so embedded newlines in filenames are not mistaken for path separators.
  REQUIRE(*file_paths == (*installed.begin()).get_files());
}

TEST_CASE("File list preserves an older installed version")
{
  reset_backend_globals();

  PackageRow older_row;
  PackageRow newer_row;
  // Identical file lists cannot tell us whether the requested version was used.
  if (!find_parallel_installed_versions(older_row, newer_row, ParallelVersionPair::DIFFERENT_FILES)) {
    SKIP("No two installed versions of a package have different file lists.");
  }
  CAPTURE(older_row.nevra, newer_row.nevra);

  auto installed_files =
      dnf_backend_get_installed_package_files(older_row.nevra, PackageDetailsContext::INSTALLED_CONTEXT);
  auto selected_files =
      dnf_backend_get_installed_package_files(older_row.nevra, PackageDetailsContext::SELECTED_VERSION);
  REQUIRE(installed_files.has_value());
  REQUIRE(selected_files == installed_files);

  auto read = BaseManager::instance().acquire_read();
  libdnf5::rpm::PackageQuery installed(read.base);
  installed.filter_installed();
  installed.filter_nevra(older_row.nevra);
  REQUIRE_FALSE(installed.empty());
  REQUIRE(*installed_files == (*installed.begin()).get_files());
}

TEST_CASE("File list query uses installed package for update rows")
{
  reset_backend_globals();

  PackageRow installed_row;
  PackageRow update_row;
  if (!find_update_pair(installed_row, update_row)) {
    SKIP("No installed package with a newer repo candidate in the test environment.");
  }

  auto installed_files =
      dnf_backend_get_installed_package_files(installed_row.nevra, PackageDetailsContext::INSTALLED_CONTEXT);
  auto upgrade_files =
      dnf_backend_get_installed_package_files(update_row.nevra, PackageDetailsContext::INSTALLED_CONTEXT);

  REQUIRE(installed_files.has_value());
  REQUIRE(upgrade_files.has_value());
  REQUIRE(upgrade_files == installed_files);
}

// Selected-version mode must not show files belonging to a different installed version.
TEST_CASE("File list selected-version mode requires exact installed package")
{
  reset_backend_globals();

  PackageRow installed_row;
  PackageRow update_row;
  if (!find_update_pair(installed_row, update_row)) {
    SKIP("No installed package with a newer repo candidate in the test environment.");
  }

  auto files = dnf_backend_get_installed_package_files(update_row.nevra, PackageDetailsContext::SELECTED_VERSION);

  REQUIRE_FALSE(files.has_value());
}
