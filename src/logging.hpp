// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------
// Diagnostic logging to the system journal and standard error.
// -----------------------------------------------------------------------------
#pragma once

#include <glib.h>

#include <cstdio>
#include <string>

enum class DnfuiLogLevel {
  MESSAGE,
  WARNING,
  ERROR,
};

inline void
dnfui_log(DnfuiLogLevel level, const std::string &message)
{
  GLogLevelFlags glib_level = G_LOG_LEVEL_MESSAGE;
  const char *priority = "5";
  if (level == DnfuiLogLevel::WARNING) {
    glib_level = G_LOG_LEVEL_WARNING;
    priority = "4";
  } else if (level == DnfuiLogLevel::ERROR) {
    glib_level = G_LOG_LEVEL_ERROR;
    priority = "3";
  }

  const GLogField fields[] = {
    { "SYSLOG_IDENTIFIER", "dnfui", -1 },
    { "GLIB_DOMAIN", "dnfui", -1 },
    { "PRIORITY", priority, -1 },
    { "MESSAGE", message.c_str(), -1 },
  };

  // IMPORTANT: Call the writers directly to avoid GLib's fatal error logging behavior.
  const GLogWriterOutput result = g_log_writer_journald(glib_level, fields, G_N_ELEMENTS(fields), nullptr);
  // Also write to standard error when it is not connected to the journal. Avoid duplicate journal entries.
  if (result == G_LOG_WRITER_UNHANDLED || !g_log_writer_is_journald(fileno(stderr))) {
    g_log_writer_standard_streams(glib_level, fields, G_N_ELEMENTS(fields), nullptr);
  }
}
