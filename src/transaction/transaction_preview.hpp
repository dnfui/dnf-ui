// SPDX-License-Identifier: MIT
// Resolved package actions shown before Apply.
#pragma once

#include <set>
#include <string>
#include <vector>

struct TransactionPreviewPackage {
  std::string label;
  std::string name;
  std::string arch;
  bool additional_removal = false;
  bool marked_install = false;

  std::string name_arch_key() const
  {
    return name + "\n" + arch;
  }
};

// IMPORTANT: The user must see the complete resolved transaction before confirming it.
// If the backend cannot represent every action, it must reject the preview rather than return a partial one.
struct TransactionPreview {
  // Human-readable warnings returned with a successful daemon resolve.
  std::string resolve_warnings;
  std::vector<TransactionPreviewPackage> install;
  std::vector<TransactionPreviewPackage> upgrade;
  std::vector<TransactionPreviewPackage> downgrade;
  std::vector<TransactionPreviewPackage> reinstall;
  std::vector<TransactionPreviewPackage> remove;
  std::vector<TransactionPreviewPackage> replaced;
  long long disk_space_delta = 0;
  bool requires_offline = false;

  // Explicit install marks use exact NEVRAs; Upgrade All does not have individual marks.
  void identify_marked_installs(const std::vector<std::string> &requested_installs)
  {
    const std::set<std::string> requested(requested_installs.begin(), requested_installs.end());
    for (auto &package : install) {
      package.marked_install = requested.count(package.label) != 0;
    }
  }

  // Compare exact NEVRAs to distinguish requested removals from additional removals in the preview.
  void identify_additional_removals(const std::vector<std::string> &requested_removals)
  {
    const std::set<std::string> requested(requested_removals.begin(), requested_removals.end());
    for (auto &package : remove) {
      package.additional_removal = requested.count(package.label) == 0;
    }
  }

  bool empty() const
  {
    return install.empty() && upgrade.empty() && downgrade.empty() && reinstall.empty() && remove.empty() &&
        replaced.empty();
  }
};
