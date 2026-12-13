// -----------------------------------------------------------------------------
// i18n.hpp
// -----------------------------------------------------------------------------
#pragma once

#ifndef GETTEXT_PACKAGE
#define GETTEXT_PACKAGE "dnf-ui"
#endif

#ifndef LOCALEDIR
#define LOCALEDIR "/usr/share/locale"
#endif

#include <glib/gi18n.h>

#include <string>

// Initialize the locale and translation domain before displaying translated text.
void dnfui_i18n_init(void);

// Keep printf format checking enabled at call sites.
std::string dnfui_i18n_format(const char *format, ...) G_GNUC_PRINTF(1, 2);

// Both format strings must accept one size_t argument. The count selects the plural form.
std::string dnfui_i18n_format_count(size_t count, const char *singular, const char *plural);

// Both format strings must accept two size_t arguments in the given order.
// NOTE: The second count selects the plural form.
std::string dnfui_i18n_format_two_counts(size_t first, size_t count, const char *singular, const char *plural);
