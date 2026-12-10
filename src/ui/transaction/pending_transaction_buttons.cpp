// -----------------------------------------------------------------------------
// src/ui/transaction/pending_transaction_buttons.cpp
// Render the selected package transaction buttons.
// -----------------------------------------------------------------------------
#include "ui/transaction/pending_transaction_view.hpp"

#include "i18n.hpp"
#include "ui/common/ui_helpers.hpp"
#include "ui/common/widgets.hpp"
#include "ui/transaction/pending_transaction_action_rows.hpp"

// -----------------------------------------------------------------------------
// Return the label for marking or unmarking an install-side action.
// -----------------------------------------------------------------------------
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

// -----------------------------------------------------------------------------
// Render the labels and icons from the resolved action state.
// -----------------------------------------------------------------------------
void
pending_transaction_update_selection_labels(PendingTransactionWidgets &widgets,
                                            const PendingTransactionSelectionActions &actions)
{
  const char *install_label = pending_transaction_install_action_label(actions);

  // Show only one unmark action, with install taking priority over reinstall and removal.
  const bool reinstall_pending = !actions.install_is_pending && actions.reinstall_is_pending;
  const bool remove_pending = !actions.install_is_pending && !reinstall_pending && actions.remove_is_pending;

  ui_helpers_set_icon_button(
      widgets.install_button, actions.install_is_pending ? "edit-clear-symbolic" : "list-add-symbolic", install_label);
  ui_helpers_set_icon_button(widgets.remove_button,
                             remove_pending ? "edit-clear-symbolic" : "user-trash-symbolic",
                             remove_pending ? _("Unmark Removal") : _("Mark for Removal"));

  if (reinstall_pending) {
    ui_helpers_set_icon_button(widgets.reinstall_button, "edit-clear-symbolic", _("Unmark Reinstall"));
  } else {
    ui_helpers_set_icon_button_with_fallback(
        widgets.reinstall_button, "document-revert-symbolic", "view-refresh-symbolic", _("Mark for Reinstall"));
  }
}

// -----------------------------------------------------------------------------
// Show the number of marked actions unless Pending is loading.
// -----------------------------------------------------------------------------
void
pending_transaction_update_pending_indicator(MainWindowUiState *widgets)
{
  if (!widgets || !widgets->query.list_pending_button) {
    return;
  }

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

// -----------------------------------------------------------------------------
// Show the current pending count and preview progress in the footer.
// -----------------------------------------------------------------------------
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
    const char *label = widgets->transaction_state.preview_request_in_progress ? _("Preparing Preview...") : _("Apply");
    ui_helpers_set_icon_button(widgets->transaction_widgets.apply_button, "system-run-symbolic", label);
  }
}

// -----------------------------------------------------------------------------
// EOF
// -----------------------------------------------------------------------------
