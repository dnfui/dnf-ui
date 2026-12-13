// -----------------------------------------------------------------------------
// src/upgrade/daemon_upgrade_target.hpp
// Package target reported by dnf5daemon's upgrade list
// -----------------------------------------------------------------------------
#pragma once

#include <string>

struct DaemonUpgradeTarget {
  std::string name;
  std::string arch;
  std::string epoch;
  std::string version;
  std::string release;
  std::string nevra;
  // Full identity includes the epoch even when it is zero.
  std::string full_nevra;
  std::string repo_id;
  std::string summary;
  unsigned long long download_size = 0;

  std::string name_arch_key() const
  {
    return name + "\n" + arch;
  }

  // Ordinary upgrades select by name and architecture, not by the candidate's exact version.
  std::string upgrade_spec() const
  {
    return name + "." + arch;
  }
};
