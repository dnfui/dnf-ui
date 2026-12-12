// -----------------------------------------------------------------------------
// src/ui/package_table/package_table_status.cpp
// Package table status rendering helpers
// -----------------------------------------------------------------------------
#include "ui/package_table/package_table_status.hpp"

#include "i18n.hpp"
#include "ui/transaction/pending_transaction_action_rows.hpp"

#include <string>

const char *
package_table_status_text(PackageInstallState state)
{
  switch (state) {
  case PackageInstallState::INSTALLED:
    return _("Installed");
  case PackageInstallState::LOCAL_ONLY:
    return _("Installed (local only)");
  case PackageInstallState::INSTALLED_NEWER_THAN_REPO:
    return _("Installed (newer than repo)");
  case PackageInstallState::UPGRADEABLE:
    return _("Newer in repository");
  case PackageInstallState::DOWNGRADEABLE:
    return _("Older in repository");
  case PackageInstallState::AVAILABLE:
  default:
    return _("Available");
  }
}

// When versions are listed separately, distinguish the installed package from its available update.
const char *
package_table_status_text_for_resolved_row(const PackageTableRow &row,
                                           const PendingTransactionActionRows &action_rows,
                                           bool exact_available_rows)
{
  if (action_rows.state == PackageInstallState::UPGRADEABLE && exact_available_rows) {
    if (action_rows.has_installed_row && row.row.nevra == action_rows.installed_row.nevra) {
      return _("Installed, update available");
    }

    if (action_rows.has_install_row && row.row.nevra == action_rows.install_row.nevra) {
      return _("Available update");
    }
  }

  return package_table_status_text(action_rows.state);
}

static GtkWidget *
status_cell_label(GtkWidget *cell)
{
  GtkWidget *label = static_cast<GtkWidget *>(g_object_get_data(G_OBJECT(cell), "package-status-label"));

  return label ? label : cell;
}

static GtkWidget *
status_cell_icon(GtkWidget *cell)
{
  return static_cast<GtkWidget *>(g_object_get_data(G_OBJECT(cell), "package-status-icon"));
}

static bool
displayed_view_projects_installed_actions(const PackageTableStatusContext &context)
{
  return displayed_package_query_uses_compact_rows(context.displayed_query);
}

static bool
displayed_view_projects_upgrade_actions(const PackageTableStatusContext &context)
{
  return displayed_package_query_projects_upgrade_actions(context.displayed_query);
}

static bool
displayed_view_uses_exact_available_rows(const PackageTableStatusContext &context)
{
  return displayed_package_query_uses_exact_available_rows(context.displayed_query);
}

static bool
pending_action_matches_row(const PackageTableStatusContext &context,
                           const PendingAction &action,
                           const PackageTableRow &row,
                           const PendingTransactionActionRows &action_rows)
{
  // Removal and reinstall belong to an exact installed version, even if a compact row represents its update.
  if (action.type == PendingAction::REMOVE || action.type == PendingAction::REINSTALL) {
    if (!action_rows.has_installed_row || action.nevra != action_rows.installed_row.nevra) {
      return false;
    }

    return pending_transaction_selection_allows_installed_action(
        row.row, action_rows, displayed_view_projects_installed_actions(context));
  }

  if (action.type == PendingAction::INSTALL || action.type == PendingAction::DOWNGRADE) {
    if (action.nevra == row.row.nevra) {
      return true;
    }

    // Keep an existing mark visible when the resolved pending target differs from the displayed row.
    return action_rows.install_action_from_pending && action_rows.has_install_row &&
        action.nevra == action_rows.install_row.nevra;
  }

  if (action.type != PendingAction::UPGRADE) {
    return false;
  }

  // A pending upgrade must not appear on an older available version offered for downgrade.
  if (!action_rows.install_is_upgrade) {
    return false;
  }

  if (action.nevra == row.row.nevra) {
    return true;
  }

  const DaemonUpgradeTarget *upgrade_target = row.upgrade_target();
  if (upgrade_target && action.nevra == upgrade_target->nevra) {
    return true;
  }

  if ((action_rows.has_install_row && action.nevra == action_rows.install_row.nevra) ||
      (action_rows.has_installed_row && action.nevra == action_rows.installed_row.nevra)) {
    return pending_transaction_selection_allows_install_action(
        row.row, action_rows, displayed_view_projects_upgrade_actions(context));
  }

  return false;
}

bool
package_table_pending_action_for_resolved_row(const PackageTableStatusContext &context,
                                              const PackageTableRow &row,
                                              const PendingTransactionActionRows &action_rows,
                                              PendingAction::Type &out_type)
{
  for (const auto &action : context.pending_actions) {
    if (pending_action_matches_row(context, action, row, action_rows)) {
      out_type = action.type;
      return true;
    }
  }

  return false;
}

const char *
package_table_pending_action_status_text(PendingAction::Type action_type, PackageInstallState install_state)
{
  switch (action_type) {
  case PendingAction::INSTALL:
    return _("Pending Install");
  case PendingAction::UPGRADE:
    return _("Pending Upgrade");
  case PendingAction::DOWNGRADE:
    return _("Pending Downgrade");
  case PendingAction::REINSTALL:
    return _("Pending Reinstall");
  case PendingAction::REMOVE:
    return _("Pending Removal");
  }

  return package_table_status_text(install_state);
}

// A name-only upgrade does not promise the architecture shown in the marked row.
const char *
package_table_pending_view_status_text(const PendingAction &action)
{
  if (action.type == PendingAction::UPGRADE && !action.upgrade_name.empty()) {
    return _("Pending Upgrade (architecture chosen by DNF)");
  }

  return package_table_pending_action_status_text(action.type, PackageInstallState::AVAILABLE);
}

const char *
package_table_pending_action_css_class_for_type(PendingAction::Type action_type)
{
  switch (action_type) {
  case PendingAction::INSTALL:
  case PendingAction::UPGRADE:
  case PendingAction::DOWNGRADE:
    return "package-status-pending-install";
  case PendingAction::REINSTALL:
    return "package-status-pending-reinstall";
  case PendingAction::REMOVE:
    return "package-status-pending-remove";
  }

  return nullptr;
}

static const char *
pending_icon_name(PendingAction::Type action_type, PackageInstallState)
{
  switch (action_type) {
  case PendingAction::INSTALL:
    return "list-add-symbolic";
  case PendingAction::UPGRADE:
    return "view-refresh-symbolic";
  case PendingAction::DOWNGRADE:
    return "view-refresh-symbolic";
  case PendingAction::REINSTALL:
    return "view-refresh-symbolic";
  case PendingAction::REMOVE:
    return "user-trash-symbolic";
  }

  return nullptr;
}

static const char *
status_icon_name(PackageInstallState state)
{
  switch (state) {
  case PackageInstallState::INSTALLED:
  case PackageInstallState::LOCAL_ONLY:
  case PackageInstallState::INSTALLED_NEWER_THAN_REPO:
    return "drive-harddisk-system-symbolic";
  case PackageInstallState::UPGRADEABLE:
    return "go-up-symbolic";
  case PackageInstallState::DOWNGRADEABLE:
    return "view-refresh-symbolic";
  case PackageInstallState::AVAILABLE:
  default:
    return "list-add-symbolic";
  }
}

static const char *
status_icon_fallback_name(PackageInstallState state)
{
  switch (state) {
  case PackageInstallState::INSTALLED:
  case PackageInstallState::LOCAL_ONLY:
  case PackageInstallState::INSTALLED_NEWER_THAN_REPO:
    return "object-select-symbolic";
  case PackageInstallState::UPGRADEABLE:
    return "view-refresh-symbolic";
  case PackageInstallState::DOWNGRADEABLE:
  case PackageInstallState::AVAILABLE:
  default:
    return nullptr;
  }
}

static void
status_image_set_icon(GtkImage *image, const char *icon_name, const char *fallback_icon_name)
{
  if (!image) {
    return;
  }

  if (icon_name && icon_name[0] != '\0' && fallback_icon_name && fallback_icon_name[0] != '\0') {
    GIcon *gicon = g_themed_icon_new(icon_name);
    g_themed_icon_append_name(G_THEMED_ICON(gicon), fallback_icon_name);
    gtk_image_set_from_gicon(image, gicon);
    g_object_unref(gicon);
    return;
  }

  gtk_image_set_from_icon_name(image, icon_name);
}

void
package_table_update_resolved_status_icon(GtkImage *image,
                                          PackageInstallState install_state,
                                          std::optional<PendingAction::Type> pending_action)
{
  const char *icon_name = status_icon_name(install_state);
  const char *fallback_icon_name = status_icon_fallback_name(install_state);
  if (pending_action) {
    icon_name = pending_icon_name(*pending_action, install_state);
    fallback_icon_name = nullptr;
  }

  status_image_set_icon(image, icon_name, fallback_icon_name);
  gtk_widget_set_visible(GTK_WIDGET(image), icon_name != nullptr);
}

// GTK reuses table cells, so clear the previous package's styling before displaying another package.
void
package_table_clear_status_css(GtkWidget *cell)
{
  gtk_widget_remove_css_class(cell, "package-status-available");
  gtk_widget_remove_css_class(cell, "package-status-installed");
  gtk_widget_remove_css_class(cell, "package-status-local-only");
  gtk_widget_remove_css_class(cell, "package-status-upgradeable");
  gtk_widget_remove_css_class(cell, "package-status-installed-upgradeable");
  gtk_widget_remove_css_class(cell, "package-status-downgradeable");
  gtk_widget_remove_css_class(cell, "package-status-installed-newer");
  package_table_clear_pending_action_css(cell);

  if (GtkWidget *icon = status_cell_icon(cell)) {
    gtk_widget_set_visible(icon, FALSE);
  }
}

void
package_table_clear_pending_action_css(GtkWidget *cell)
{
  gtk_widget_remove_css_class(cell, "package-status-pending-install");
  gtk_widget_remove_css_class(cell, "package-status-pending-reinstall");
  gtk_widget_remove_css_class(cell, "package-status-pending-remove");
}

void
package_table_apply_resolved_status_label(GtkWidget *cell,
                                          const PackageTableStatusContext &context,
                                          const PackageTableRow &row,
                                          const PendingTransactionActionRows &action_rows,
                                          const char *text,
                                          std::optional<PendingAction::Type> pending_action)
{
  PackageInstallState install_state = action_rows.state;
  const bool exact_available_rows = displayed_view_uses_exact_available_rows(context);

  GtkWidget *label = status_cell_label(cell);
  gtk_label_set_text(GTK_LABEL(label), text);

  package_table_clear_status_css(cell);

  if (GtkWidget *icon = status_cell_icon(cell)) {
    package_table_update_resolved_status_icon(GTK_IMAGE(icon), install_state, pending_action);
  }

  if (pending_action) {
    const char *pending_class = package_table_pending_action_css_class_for_type(*pending_action);
    gtk_widget_add_css_class(cell, pending_class);
  } else {
    if (install_state == PackageInstallState::LOCAL_ONLY) {
      gtk_widget_add_css_class(cell, "package-status-local-only");
    } else if (install_state == PackageInstallState::INSTALLED) {
      gtk_widget_add_css_class(cell, "package-status-installed");
    } else if (install_state == PackageInstallState::INSTALLED_NEWER_THAN_REPO) {
      gtk_widget_add_css_class(cell, "package-status-installed-newer");
    } else if (install_state == PackageInstallState::UPGRADEABLE) {
      if (exact_available_rows && action_rows.has_installed_row && row.row.nevra == action_rows.installed_row.nevra) {
        gtk_widget_add_css_class(cell, "package-status-installed-upgradeable");
      } else {
        gtk_widget_add_css_class(cell, "package-status-upgradeable");
      }
    } else if (install_state == PackageInstallState::DOWNGRADEABLE) {
      gtk_widget_add_css_class(cell, "package-status-downgradeable");
    } else {
      gtk_widget_add_css_class(cell, "package-status-available");
    }
  }
}
