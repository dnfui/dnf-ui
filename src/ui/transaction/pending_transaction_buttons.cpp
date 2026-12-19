// SPDX-License-Identifier: MIT
// Render the selected package transaction buttons.
#include "ui/transaction/pending_transaction_view.hpp"

#include "i18n.hpp"
#include "ui/common/ui_helpers.hpp"
#include "ui/common/widgets.hpp"
#include "ui/transaction/pending_transaction_action_rows.hpp"

const char *
pending_transaction_install_action_label(const PendingTransactionSelectionActions &actions)
{
  if (actions.rows.install_is_upgrade) {
    return actions.install_is_pending ? _("Unmark Upgrade") : _("Mark for Upgrade");
  }
  if (actions.rows.install_is_downgrade) {
    return actions.install_is_pending ? _("Unmark Downgrade") : _("Mark for Downgrade");
  }
  return actions.install_is_pending ? _("Unmark Install") : _("Mark for Install");
}

const char *
pending_transaction_install_action_icon(const PendingTransactionSelectionActions &actions)
{
  if (actions.install_is_pending) {
    return "edit-clear-symbolic";
  }

  if (actions.rows.install_is_upgrade) {
    return ui_helpers_icon_name_with_fallback("software-update-available-symbolic", "view-refresh-symbolic");
  }

  if (actions.rows.install_is_downgrade) {
    return ui_helpers_icon_name_with_fallback("document-revert-symbolic", "view-refresh-symbolic");
  }

  return "list-add-symbolic";
}

PrimaryMarkAction
pending_transaction_update_selection_buttons(PendingTransactionWidgets &widgets,
                                             const PendingTransactionSelectionActions &actions)
{
  // Show only one Unmark label. Install, upgrade and downgrade take priority, followed by reinstall and removal.
  const bool reinstall_pending = !actions.install_is_pending && actions.reinstall_is_pending;
  const bool remove_pending = !actions.install_is_pending && !reinstall_pending && actions.remove_is_pending;

  const char *remove_icon = remove_pending ? "edit-clear-symbolic" : "user-trash-symbolic";
  const char *remove_label = remove_pending ? _("Unmark Removal") : _("Mark for Removal");
  ui_helpers_set_icon_button(widgets.remove_button, remove_icon, remove_label);

  if (reinstall_pending) {
    ui_helpers_set_icon_button(widgets.reinstall_button, "edit-clear-symbolic", _("Unmark Reinstall"));
  } else {
    ui_helpers_set_icon_button_with_fallback(
        widgets.reinstall_button, "document-revert-symbolic", "view-refresh-symbolic", _("Mark for Reinstall"));
  }

  // Keep the upgrade or downgrade shortcut when both actions are available.
  if (actions.can_install) {
    ui_helpers_set_icon_button(widgets.primary_mark_button,
                               pending_transaction_install_action_icon(actions),
                               pending_transaction_install_action_label(actions));
    return PrimaryMarkAction::INSTALL_SIDE;
  }

  if (actions.can_remove) {
    ui_helpers_set_icon_button(widgets.primary_mark_button, remove_icon, remove_label);
    return PrimaryMarkAction::REMOVE;
  }

  return PrimaryMarkAction::NONE;
}

void
pending_transaction_update_pending_indicator(MainWindowUiState *widgets)
{
  if (!widgets || !widgets->query.list_pending_button) {
    return;
  }

  // Leave the Stop label in place while the Pending list is loading.
  if (widgets->query_state.active_request.cancellable &&
      widgets->query_state.active_request.kind == PackageListRequestKind::LIST_PENDING) {
    return;
  }

  const size_t count = widgets->transaction_state.actions.size();
  std::string label = _("Pending");
  if (count > 0) {
    label = dnfui_i18n_format_count(count, "Pending (%zu)", "Pending (%zu)");
  }
  ui_helpers_set_icon_button(widgets->query.list_pending_button, "view-list-symbolic", label.c_str());
}

void
pending_transaction_update_footer(MainWindowUiState *widgets)
{
  if (!widgets) {
    return;
  }

  pending_transaction_update_pending_indicator(widgets);

  const size_t count = widgets->transaction_state.actions.size();
  if (widgets->transaction_widgets.pending_count_label) {
    const std::string label = count == 0 ? _("No pending changes.")
                                         : dnfui_i18n_format_count(count, "%zu pending change", "%zu pending changes");
    gtk_label_set_text(widgets->transaction_widgets.pending_count_label, label.c_str());
  }

  if (widgets->transaction_widgets.apply_button) {
    const char *label =
        widgets->transaction_state.preview_request_in_progress ? _("Preparing Preview...") : _("Review Changes...");
    ui_helpers_set_icon_button(widgets->transaction_widgets.apply_button, "system-run-symbolic", label);
  }
}
