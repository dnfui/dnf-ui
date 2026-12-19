// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------
// Transaction dialog helpers
//
// Owns the confirmation and error dialogs used around transaction preview and apply.
// The live progress window is handled in transaction_progress.cpp.
// -----------------------------------------------------------------------------
#include "ui/transaction/transaction_dialogs.hpp"

#include "i18n.hpp"
#include "transaction/transaction_preview.hpp"
#include "ui/common/ui_helpers.hpp"
#include "ui/common/widgets.hpp"
#include "ui/window/window_action_availability.hpp"

#include <memory>
#include <vector>

// Keep the window state alive until the dialog and its callbacks are gone, even if the main window is destroyed.
struct SummaryDialogApplyData {
  std::shared_ptr<MainWindowUiState> widgets;
  TransactionApplyCallback on_apply;
  TransactionApplyCallback on_cancel;
  bool apply_requested;
};

static void
summary_dialog_apply_data_free(gpointer p)
{
  SummaryDialogApplyData *data = static_cast<SummaryDialogApplyData *>(p);
  delete data;
}

// Restrict only the main window so other windows, such as transaction history, remain usable.
// Track confirmation separately from Apply so closing the dialog cannot unlock an active transaction.
static void
set_confirmation_dialog_open(MainWindowUiState *widgets, bool open)
{
  widgets->transaction_state.confirmation_dialog_open = open;
  window_update_main_window_sensitivity(widgets);
}

static std::string
format_transaction_space_change(long long delta_bytes)
{
  if (delta_bytes == 0) {
    return _("Disk space usage will be unchanged.");
  }

  unsigned long long abs_bytes =
      delta_bytes > 0 ? static_cast<unsigned long long>(delta_bytes) : static_cast<unsigned long long>(-delta_bytes);
  char *formatted = g_format_size(abs_bytes);
  std::string line;

  if (delta_bytes > 0) {
    line = dnfui_i18n_format(_("%s extra disk space will be used."), formatted);
  } else {
    line = dnfui_i18n_format(_("%s of disk space will be freed."), formatted);
  }

  g_free(formatted);
  return line;
}

static void
append_transaction_summary_section(GtkBox *parent,
                                   const char *title,
                                   const std::vector<std::string> &items,
                                   const char *icon_name,
                                   const char *fallback_icon_name)
{
  if (!parent || !title || items.empty()) {
    return;
  }

  GtkWidget *section = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
  gtk_box_append(parent, section);

  GtkWidget *heading_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_box_append(GTK_BOX(section), heading_box);

  GtkWidget *icon = gtk_image_new_from_icon_name(ui_helpers_icon_name_with_fallback(icon_name, fallback_icon_name));
  gtk_image_set_pixel_size(GTK_IMAGE(icon), 18);
  gtk_box_append(GTK_BOX(heading_box), icon);

  GtkWidget *heading = gtk_label_new(nullptr);
  gchar *markup = g_markup_printf_escaped("<b>%s</b>", title);
  gtk_label_set_markup(GTK_LABEL(heading), markup);
  g_free(markup);
  gtk_label_set_xalign(GTK_LABEL(heading), 0.0f);
  gtk_box_append(GTK_BOX(heading_box), heading);

  GtkWidget *items_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
  gtk_widget_set_margin_start(items_box, 26);
  gtk_box_append(GTK_BOX(section), items_box);

  for (const auto &item : items) {
    GtkWidget *label = gtk_label_new(item.c_str());
    gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(label), TRUE);
    // Allow copying package names without adding every package label to keyboard navigation.
    gtk_label_set_selectable(GTK_LABEL(label), TRUE);
    gtk_widget_set_focusable(label, FALSE);
    gtk_box_append(GTK_BOX(items_box), label);
  }
}

static void
append_transaction_package_summary_section(GtkBox *parent,
                                           const char *title,
                                           const std::vector<TransactionPreviewPackage> &packages,
                                           const char *icon_name,
                                           const char *fallback_icon_name)
{
  std::vector<std::string> labels;
  labels.reserve(packages.size());
  for (const auto &package : packages) {
    labels.push_back(package.label);
  }

  append_transaction_summary_section(parent, title, labels, icon_name, fallback_icon_name);
}

void
transaction_dialogs_show_summary_dialog(MainWindowUiState *widgets,
                                        const TransactionPreview &preview,
                                        TransactionApplyCallback on_apply,
                                        TransactionApplyCallback on_cancel)
{
  GtkWindow *dialog = GTK_WINDOW(gtk_window_new());
  gtk_window_set_title(dialog, _("Summary"));
  gtk_window_set_default_size(dialog, 760, 520);

  GtkRoot *root = gtk_widget_get_root(GTK_WIDGET(widgets->query.entry));
  if (root && GTK_IS_WINDOW(root)) {
    GtkWindow *parent = GTK_WINDOW(root);
    if (GtkApplication *app = gtk_window_get_application(parent)) {
      gtk_window_set_application(dialog, app);
    }
    gtk_window_set_transient_for(dialog, parent);
    gtk_window_set_destroy_with_parent(dialog, TRUE);
  }

  GtkWidget *outer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
  gtk_widget_set_margin_start(outer, 12);
  gtk_widget_set_margin_end(outer, 12);
  gtk_widget_set_margin_top(outer, 12);
  gtk_widget_set_margin_bottom(outer, 12);
  gtk_window_set_child(dialog, outer);

  GtkWidget *title = gtk_label_new(nullptr);
  gchar *title_markup =
      g_markup_printf_escaped("<big><b>%s</b></big>",
                              preview.requires_offline ? _("Prepare the following changes for the next reboot?")
                                                       : _("Apply the following changes?"));
  gtk_label_set_markup(GTK_LABEL(title), title_markup);
  g_free(title_markup);
  gtk_label_set_xalign(GTK_LABEL(title), 0.0f);
  gtk_label_set_wrap(GTK_LABEL(title), TRUE);
  gtk_box_append(GTK_BOX(outer), title);

  GtkWidget *intro =
      gtk_label_new(_("Review the changes below. The list includes any dependencies and other changes DNF added."));
  gtk_label_set_xalign(GTK_LABEL(intro), 0.0f);
  gtk_label_set_wrap(GTK_LABEL(intro), TRUE);
  gtk_box_append(GTK_BOX(outer), intro);

  // Explain the reboot requirement before confirmation so the user knows that Apply will only prepare changes.
  if (preview.requires_offline) {
    GtkWidget *notice_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_append(GTK_BOX(outer), notice_box);

    GtkWidget *notice_icon = gtk_image_new_from_icon_name(
        ui_helpers_icon_name_with_fallback("system-reboot-symbolic", "view-refresh-symbolic"));
    gtk_widget_set_valign(notice_icon, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(notice_box), notice_icon);

    GtkWidget *notice = gtk_label_new(
        _("These changes update the package service itself. To prevent it from restarting during installation, "
          "all changes listed here will be applied at your next reboot. The computer will not restart now."));
    gtk_label_set_xalign(GTK_LABEL(notice), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(notice), TRUE);
    gtk_widget_set_hexpand(notice, TRUE);
    gtk_box_append(GTK_BOX(notice_box), notice);
  }

  GtkWidget *scroller = gtk_scrolled_window_new();
  gtk_scrolled_window_set_has_frame(GTK_SCROLLED_WINDOW(scroller), TRUE);
  gtk_scrolled_window_set_overlay_scrolling(GTK_SCROLLED_WINDOW(scroller), FALSE);
  gtk_widget_set_hexpand(scroller, TRUE);
  gtk_widget_set_vexpand(scroller, TRUE);
  gtk_box_append(GTK_BOX(outer), scroller);

  GtkWidget *contents = gtk_box_new(GTK_ORIENTATION_VERTICAL, 18);
  gtk_widget_set_margin_start(contents, 6);
  gtk_widget_set_margin_end(contents, 6);
  gtk_widget_set_margin_top(contents, 6);
  gtk_widget_set_margin_bottom(contents, 6);
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroller), contents);

  if (!preview.resolve_warnings.empty()) {
    append_transaction_summary_section(GTK_BOX(contents),
                                       _("Warnings"),
                                       { preview.resolve_warnings },
                                       "dialog-warning-symbolic",
                                       "dialog-information-symbolic");
  }

  // Show every resolved package change from dnf5daemon, including changes the user did not mark.
  std::vector<std::string> marked_installs;
  std::vector<std::string> other_installs;
  for (const auto &package : preview.install) {
    (package.marked_install ? marked_installs : other_installs).push_back(package.label);
  }
  if (marked_installs.empty()) {
    append_transaction_summary_section(
        GTK_BOX(contents), _("To be installed"), other_installs, "list-add-symbolic", "document-new-symbolic");
  } else {
    append_transaction_summary_section(
        GTK_BOX(contents), _("Marked for installation"), marked_installs, "list-add-symbolic", "document-new-symbolic");
    append_transaction_summary_section(GTK_BOX(contents),
                                       _("Other packages to install"),
                                       other_installs,
                                       "list-add-symbolic",
                                       "document-new-symbolic");
  }
  append_transaction_package_summary_section(GTK_BOX(contents),
                                             _("To be upgraded"),
                                             preview.upgrade,
                                             "software-update-available-symbolic",
                                             "view-refresh-symbolic");
  append_transaction_package_summary_section(
      GTK_BOX(contents), _("To be downgraded"), preview.downgrade, "go-down-symbolic", "pan-down-symbolic");
  append_transaction_package_summary_section(GTK_BOX(contents),
                                             _("To be reinstalled"),
                                             preview.reinstall,
                                             "document-revert-symbolic",
                                             "view-refresh-symbolic");
  // Separate unrequested removals so they are easy to identify before approving the transaction.
  std::vector<std::string> selected_removals;
  std::vector<std::string> additional_removals;
  for (const auto &package : preview.remove) {
    (package.additional_removal ? additional_removals : selected_removals).push_back(package.label);
  }
  append_transaction_summary_section(
      GTK_BOX(contents), _("To be removed"), selected_removals, "user-trash-symbolic", "list-remove-symbolic");
  append_transaction_summary_section(GTK_BOX(contents),
                                     _("Additional removals"),
                                     additional_removals,
                                     "dialog-warning-symbolic",
                                     "dialog-information-symbolic");
  append_transaction_package_summary_section(GTK_BOX(contents),
                                             _("To be replaced"),
                                             preview.replaced,
                                             "view-refresh-symbolic",
                                             "emblem-synchronizing-symbolic");

  GtkWidget *summary_heading_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_box_append(GTK_BOX(outer), summary_heading_box);

  GtkWidget *summary_icon = gtk_image_new_from_icon_name(
      ui_helpers_icon_name_with_fallback("view-list-symbolic", "dialog-information-symbolic"));
  gtk_image_set_pixel_size(GTK_IMAGE(summary_icon), 18);
  gtk_box_append(GTK_BOX(summary_heading_box), summary_icon);

  GtkWidget *summary_heading = gtk_label_new(nullptr);
  gchar *summary_markup = g_markup_printf_escaped("<b>%s</b>", _("Summary"));
  gtk_label_set_markup(GTK_LABEL(summary_heading), summary_markup);
  g_free(summary_markup);
  gtk_label_set_xalign(GTK_LABEL(summary_heading), 0.0f);
  gtk_box_append(GTK_BOX(summary_heading_box), summary_heading);

  GtkWidget *summary_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
  gtk_widget_set_margin_start(summary_box, 26);
  gtk_box_append(GTK_BOX(outer), summary_box);

  auto append_summary_line = [&](const std::string &line) {
    GtkWidget *label = gtk_label_new(line.c_str());
    gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(label), TRUE);
    gtk_box_append(GTK_BOX(summary_box), label);
  };

  if (!preview.install.empty()) {
    append_summary_line(dnfui_i18n_format_count(
        preview.install.size(), "%zu package will be installed.", "%zu packages will be installed."));
  }
  if (!preview.upgrade.empty()) {
    append_summary_line(dnfui_i18n_format_count(
        preview.upgrade.size(), "%zu package will be upgraded.", "%zu packages will be upgraded."));
  }
  if (!preview.downgrade.empty()) {
    append_summary_line(dnfui_i18n_format_count(
        preview.downgrade.size(), "%zu package will be downgraded.", "%zu packages will be downgraded."));
  }
  if (!preview.reinstall.empty()) {
    append_summary_line(dnfui_i18n_format_count(
        preview.reinstall.size(), "%zu package will be reinstalled.", "%zu packages will be reinstalled."));
  }
  if (!preview.remove.empty()) {
    append_summary_line(dnfui_i18n_format_count(
        preview.remove.size(), "%zu package will be removed.", "%zu packages will be removed."));
  }
  if (!preview.replaced.empty()) {
    append_summary_line(dnfui_i18n_format_count(
        preview.replaced.size(), "%zu package will be replaced.", "%zu packages will be replaced."));
  }
  append_summary_line(format_transaction_space_change(preview.disk_space_delta));

  GtkWidget *button_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_widget_set_halign(button_box, GTK_ALIGN_END);
  gtk_box_append(GTK_BOX(outer), button_box);

  GtkWidget *cancel_button = gtk_button_new_with_label(_("Cancel"));
  gtk_box_append(GTK_BOX(button_box), cancel_button);

  GtkWidget *apply_button = gtk_button_new_with_label(preview.requires_offline ? _("Prepare for Reboot") : _("Apply"));
  gtk_widget_add_css_class(apply_button, "suggested-action");
  gtk_box_append(GTK_BOX(button_box), apply_button);

  auto *apply_data = new SummaryDialogApplyData { widgets->shared_from_this(), on_apply, on_cancel, false };

  g_object_set_data_full(G_OBJECT(dialog), "summary-dialog-apply-data", apply_data, summary_dialog_apply_data_free);
  set_confirmation_dialog_open(widgets, true);

  g_signal_connect_swapped(cancel_button, "clicked", G_CALLBACK(gtk_window_close), dialog);

  GtkShortcutController *shortcuts = GTK_SHORTCUT_CONTROLLER(gtk_shortcut_controller_new());
  gtk_shortcut_controller_set_scope(shortcuts, GTK_SHORTCUT_SCOPE_MANAGED);
  gtk_shortcut_controller_add_shortcut(shortcuts,
                                       gtk_shortcut_new(gtk_keyval_trigger_new(GDK_KEY_Escape, GdkModifierType(0)),
                                                        gtk_callback_action_new(
                                                            +[](GtkWidget *window, GVariant *, gpointer) -> gboolean {
                                                              gtk_window_close(GTK_WINDOW(window));
                                                              return TRUE;
                                                            },
                                                            nullptr,
                                                            nullptr)));
  gtk_widget_add_controller(GTK_WIDGET(dialog), GTK_EVENT_CONTROLLER(shortcuts));
  gtk_window_set_focus(dialog, cancel_button);

  g_signal_connect(dialog,
                   "destroy",
                   G_CALLBACK(+[](GtkWidget *widget, gpointer) {
                     SummaryDialogApplyData *data = static_cast<SummaryDialogApplyData *>(
                         g_object_get_data(G_OBJECT(widget), "summary-dialog-apply-data"));
                     // IMPORTANT: Release only the confirmation lock. Apply may already hold its own window lock.
                     if (data && data->widgets) {
                       set_confirmation_dialog_open(data->widgets.get(), false);
                     }
                     if (!data || data->apply_requested || !data->widgets || data->widgets->window_state.destroyed ||
                         !data->on_cancel) {
                       return;
                     }

                     // Cancel and window close share this path. The caller releases the unused daemon session.
                     data->on_cancel(data->widgets.get());
                   }),
                   nullptr);

  g_signal_connect(apply_button,
                   "clicked",
                   G_CALLBACK(+[](GtkButton *button, gpointer user_data) {
                     SummaryDialogApplyData *data = static_cast<SummaryDialogApplyData *>(user_data);
                     if (!data || data->apply_requested) {
                       return;
                     }
                     // IMPORTANT: Record approval before invoking Apply so dialog destruction cannot cancel the
                     // request.
                     data->apply_requested = true;
                     GtkRoot *root = gtk_widget_get_root(GTK_WIDGET(button));
                     if (data->widgets && !data->widgets->window_state.destroyed && data->on_apply) {
                       data->on_apply(data->widgets.get());
                     }
                     if (root && GTK_IS_WINDOW(root)) {
                       gtk_window_destroy(GTK_WINDOW(root));
                     }
                   }),
                   apply_data);

  gtk_window_present(dialog);
}

// The stored offline transaction may have been prepared by another application.
void
transaction_dialogs_confirm_discard(MainWindowUiState *widgets, TransactionApplyCallback on_discard)
{
  GtkRoot *root = gtk_widget_get_root(GTK_WIDGET(widgets->query.entry));
  if (!root || !GTK_IS_WINDOW(root)) {
    return;
  }

  GtkWindow *dialog = GTK_WINDOW(gtk_window_new());
  gtk_window_set_title(dialog, _("Discard Prepared Updates"));
  gtk_window_set_default_size(dialog, 480, -1);
  gtk_window_set_transient_for(dialog, GTK_WINDOW(root));
  gtk_window_set_destroy_with_parent(dialog, TRUE);
  gtk_window_set_modal(dialog, TRUE);

  GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
  gtk_widget_set_margin_start(box, 16);
  gtk_widget_set_margin_end(box, 16);
  gtk_widget_set_margin_top(box, 16);
  gtk_widget_set_margin_bottom(box, 16);
  gtk_window_set_child(dialog, box);

  GtkWidget *notice = gtk_label_new(
      _("Discard the updates prepared for the next reboot? This removes DNF's stored transaction and downloaded "
        "packages, even if another application prepared them. It does not undo installed changes or clear your "
        "current package marks."));
  gtk_label_set_wrap(GTK_LABEL(notice), TRUE);
  gtk_label_set_xalign(GTK_LABEL(notice), 0.0f);
  gtk_box_append(GTK_BOX(box), notice);

  GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_widget_set_halign(buttons, GTK_ALIGN_END);
  gtk_box_append(GTK_BOX(box), buttons);
  GtkWidget *cancel = gtk_button_new_with_label(_("Cancel"));
  GtkWidget *discard = gtk_button_new_with_label(_("Discard"));
  gtk_widget_add_css_class(discard, "destructive-action");
  gtk_box_append(GTK_BOX(buttons), cancel);
  gtk_box_append(GTK_BOX(buttons), discard);

  auto *data = new SummaryDialogApplyData { widgets->shared_from_this(), on_discard, nullptr, false };
  g_object_set_data_full(G_OBJECT(dialog), "discard-dialog-data", data, summary_dialog_apply_data_free);
  set_confirmation_dialog_open(widgets, true);
  g_signal_connect_swapped(cancel, "clicked", G_CALLBACK(gtk_window_destroy), dialog);
  g_signal_connect(dialog,
                   "destroy",
                   G_CALLBACK(+[](GtkWidget *, gpointer user_data) {
                     auto *data = static_cast<SummaryDialogApplyData *>(user_data);
                     set_confirmation_dialog_open(data->widgets.get(), false);
                   }),
                   data);
  g_signal_connect(discard,
                   "clicked",
                   G_CALLBACK(+[](GtkButton *button, gpointer user_data) {
                     auto *data = static_cast<SummaryDialogApplyData *>(user_data);
                     if (data->apply_requested) {
                       return;
                     }
                     // Start the discard operation before closing the dialog so its Apply lock is already set.
                     data->apply_requested = true;
                     GtkRoot *root = gtk_widget_get_root(GTK_WIDGET(button));
                     if (!data->widgets->window_state.destroyed && data->on_apply) {
                       data->on_apply(data->widgets.get());
                     }
                     gtk_window_destroy(GTK_WINDOW(root));
                   }),
                   data);
  gtk_widget_grab_focus(cancel);
  gtk_window_present(dialog);
}

void
transaction_dialogs_show_error_dialog(MainWindowUiState *widgets,
                                      const char *title,
                                      const char *intro,
                                      const std::string &details,
                                      const char *icon_name)
{
  if (!widgets || !title || !intro) {
    return;
  }

  GtkWindow *dialog = GTK_WINDOW(gtk_window_new());
  gtk_window_set_title(dialog, title);
  gtk_window_set_default_size(dialog, 760, 420);
  gtk_window_set_modal(dialog, TRUE);

  GtkRoot *root = gtk_widget_get_root(GTK_WIDGET(widgets->query.entry));
  if (root && GTK_IS_WINDOW(root)) {
    GtkWindow *parent = GTK_WINDOW(root);
    if (GtkApplication *app = gtk_window_get_application(parent)) {
      gtk_window_set_application(dialog, app);
    }
    gtk_window_set_transient_for(dialog, parent);
    gtk_window_set_destroy_with_parent(dialog, TRUE);
  }

  GtkWidget *outer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
  gtk_widget_set_margin_start(outer, 12);
  gtk_widget_set_margin_end(outer, 12);
  gtk_widget_set_margin_top(outer, 12);
  gtk_widget_set_margin_bottom(outer, 12);
  gtk_window_set_child(dialog, outer);

  GtkWidget *heading_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_box_append(GTK_BOX(outer), heading_box);

  if (icon_name) {
    GtkWidget *icon = gtk_image_new_from_icon_name(icon_name);
    gtk_image_set_pixel_size(GTK_IMAGE(icon), 24);
    gtk_box_append(GTK_BOX(heading_box), icon);
  }

  GtkWidget *heading = gtk_label_new(nullptr);
  gchar *markup = g_markup_printf_escaped("<b>%s</b>", title);
  gtk_label_set_markup(GTK_LABEL(heading), markup);
  g_free(markup);
  gtk_label_set_xalign(GTK_LABEL(heading), 0.0f);
  gtk_box_append(GTK_BOX(heading_box), heading);

  GtkWidget *message = gtk_label_new(intro);
  gtk_label_set_xalign(GTK_LABEL(message), 0.0f);
  gtk_label_set_wrap(GTK_LABEL(message), TRUE);
  gtk_box_append(GTK_BOX(outer), message);

  GtkWidget *scroller = gtk_scrolled_window_new();
  gtk_widget_set_hexpand(scroller, TRUE);
  gtk_widget_set_vexpand(scroller, TRUE);
  gtk_box_append(GTK_BOX(outer), scroller);

  // Keep the full error output selectable so users can copy it for troubleshooting.
  GtkWidget *view = gtk_text_view_new();
  gtk_text_view_set_editable(GTK_TEXT_VIEW(view), FALSE);
  gtk_text_view_set_monospace(GTK_TEXT_VIEW(view), TRUE);
  gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(view), GTK_WRAP_WORD_CHAR);
  gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(view)), details.c_str(), -1);
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroller), view);

  GtkWidget *button_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_widget_set_halign(button_box, GTK_ALIGN_END);
  gtk_box_append(GTK_BOX(outer), button_box);

  GtkWidget *close_button = gtk_button_new_with_label(_("Close"));
  gtk_box_append(GTK_BOX(button_box), close_button);

  g_signal_connect(close_button,
                   "clicked",
                   G_CALLBACK(+[](GtkButton *button, gpointer) {
                     GtkRoot *root = gtk_widget_get_root(GTK_WIDGET(button));
                     if (root && GTK_IS_WINDOW(root)) {
                       gtk_window_destroy(GTK_WINDOW(root));
                     }
                   }),
                   nullptr);

  gtk_window_present(dialog);
}
