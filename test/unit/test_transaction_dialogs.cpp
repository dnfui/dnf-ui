// SPDX-License-Identifier: MIT
#include <catch2/catch_test_macros.hpp>

#include "test_gtk_utils.hpp"
#include "dnf5daemon_client/transaction_service_client.hpp"
#include "transaction/transaction_preview.hpp"
#include "ui/common/ui_helpers.hpp"
#include "ui/common/widgets.hpp"
#include "ui/transaction/transaction_dialogs.hpp"
#include "ui/transaction/transaction_progress.hpp"
#include "ui/window/window_action_availability.hpp"

#include <memory>

static bool
transaction_dialog_display_available()
{
  return test_gtk_display_available();
}

static GtkWindow *
find_summary_dialog(GtkWindow *parent)
{
  GListModel *windows = gtk_window_get_toplevels();
  for (guint index = 0; index < g_list_model_get_n_items(windows); ++index) {
    GtkWindow *window = GTK_WINDOW(g_list_model_get_item(windows, index));
    if (gtk_window_get_transient_for(window) == parent) {
      // The caller must release the reference returned by g_list_model_get_item.
      return window;
    }
    g_object_unref(window);
  }
  return nullptr;
}

static GtkWidget *
find_apply_button(GtkWidget *widget)
{
  if (GTK_IS_BUTTON(widget) && gtk_widget_has_css_class(widget, "suggested-action")) {
    return widget;
  }
  for (GtkWidget *child = gtk_widget_get_first_child(widget); child; child = gtk_widget_get_next_sibling(child)) {
    if (GtkWidget *button = find_apply_button(child)) {
      return button;
    }
  }
  return nullptr;
}

TEST_CASE("Transaction summary destruction preserves the Apply lock", "[gtk]")
{
  if (!transaction_dialog_display_available()) {
    SKIP("A GTK display is required for transaction dialog tests.");
  }

  auto widgets = std::make_shared<MainWindowUiState>();
  GtkWindow *parent = GTK_WINDOW(gtk_window_new());
  widgets->query.entry = GTK_ENTRY(gtk_entry_new());
  gtk_window_set_child(parent, GTK_WIDGET(widgets->query.entry));

  transaction_dialogs_show_summary_dialog(
      widgets.get(),
      TransactionPreview {},
      +[](MainWindowUiState *widgets) {
        widgets->transaction_state.apply_in_progress = true;
        window_update_main_window_sensitivity(widgets);
      },
      nullptr);

  // Keep the dialog reference to simulate disposal after Apply has already locked the main window.
  GtkWindow *dialog = find_summary_dialog(parent);
  REQUIRE(dialog != nullptr);
  GtkWidget *apply_button = find_apply_button(GTK_WIDGET(dialog));
  REQUIRE(apply_button != nullptr);
  REQUIRE_FALSE(gtk_widget_is_sensitive(GTK_WIDGET(widgets->query.entry)));
  REQUIRE(widgets->transaction_state.confirmation_dialog_open);

  g_signal_emit_by_name(apply_button, "clicked");
  REQUIRE(widgets->transaction_state.apply_in_progress);

  g_object_run_dispose(G_OBJECT(dialog));
  REQUIRE_FALSE(widgets->transaction_state.confirmation_dialog_open);
  REQUIRE_FALSE(gtk_widget_is_sensitive(GTK_WIDGET(parent)));
  REQUIRE_FALSE(gtk_widget_is_sensitive(GTK_WIDGET(widgets->query.entry)));

  g_object_unref(dialog);
  gtk_window_destroy(parent);
}

// Cancelling must also clear the prepared transaction path.
TEST_CASE("Transaction summary cancellation restores the main controls", "[gtk]")
{
  if (!transaction_dialog_display_available()) {
    SKIP("A GTK display is required for transaction dialog tests.");
  }

  auto widgets = std::make_shared<MainWindowUiState>();
  GtkWindow *parent = GTK_WINDOW(gtk_window_new());
  widgets->query.entry = GTK_ENTRY(gtk_entry_new());
  gtk_window_set_child(parent, GTK_WIDGET(widgets->query.entry));
  widgets->transaction_state.preview_transaction_path = "prepared-request";

  transaction_dialogs_show_summary_dialog(
      widgets.get(), TransactionPreview {}, nullptr, +[](MainWindowUiState *widgets) {
        widgets->transaction_state.preview_transaction_path.clear();
      });

  GtkWindow *dialog = find_summary_dialog(parent);
  REQUIRE(dialog != nullptr);
  REQUIRE_FALSE(gtk_widget_is_sensitive(GTK_WIDGET(widgets->query.entry)));

  GtkWidget *focused = gtk_window_get_focus(dialog);
  REQUIRE(GTK_IS_BUTTON(focused));
  REQUIRE(std::string(gtk_button_get_label(GTK_BUTTON(focused))) == "Cancel");

  gtk_window_close(dialog);
  g_object_run_dispose(G_OBJECT(dialog));
  REQUIRE(gtk_widget_is_sensitive(GTK_WIDGET(widgets->query.entry)));
  REQUIRE(widgets->transaction_state.preview_transaction_path.empty());
  REQUIRE_FALSE(widgets->transaction_state.confirmation_dialog_open);

  g_object_unref(dialog);
  gtk_window_destroy(parent);
}

// The user must know before confirming whether the transaction requires a reboot.
TEST_CASE("Transaction summary identifies preparation for reboot", "[gtk]")
{
  if (!transaction_dialog_display_available()) {
    SKIP("A GTK display is required for transaction dialog tests.");
  }
  auto widgets = std::make_shared<MainWindowUiState>();
  GtkWindow *parent = GTK_WINDOW(gtk_window_new());
  widgets->query.entry = GTK_ENTRY(gtk_entry_new());
  gtk_window_set_child(parent, GTK_WIDGET(widgets->query.entry));
  TransactionPreview preview;
  SECTION("ordinary changes")
  {
    preview.requires_offline = false;
  }
  SECTION("daemon changes")
  {
    preview.requires_offline = true;
  }
  transaction_dialogs_show_summary_dialog(widgets.get(), preview, nullptr, nullptr);
  GtkWindow *dialog = find_summary_dialog(parent);
  REQUIRE(dialog != nullptr);
  GtkWidget *apply = find_apply_button(GTK_WIDGET(dialog));
  REQUIRE(apply != nullptr);
  REQUIRE(std::string(gtk_button_get_label(GTK_BUTTON(apply))) ==
          (preview.requires_offline ? "Prepare for Reboot" : "Apply"));
  gtk_window_destroy(dialog);
  g_object_run_dispose(G_OBJECT(dialog));
  REQUIRE(gtk_widget_is_sensitive(GTK_WIDGET(parent)));
  g_object_unref(dialog);
  gtk_window_destroy(parent);
}

static GtkWidget *
find_label_with_text(GtkWidget *widget, const char *text)
{
  if (GTK_IS_LABEL(widget) && g_strcmp0(gtk_label_get_text(GTK_LABEL(widget)), text) == 0) {
    return widget;
  }
  for (GtkWidget *child = gtk_widget_get_first_child(widget); child; child = gtk_widget_get_next_sibling(child)) {
    if (GtkWidget *label = find_label_with_text(child, text)) {
      return label;
    }
  }
  return nullptr;
}

TEST_CASE("Transaction summary distinguishes marked installs from other packages", "[gtk]")
{
  if (!transaction_dialog_display_available()) {
    SKIP("A GTK display is required for transaction dialog tests.");
  }

  auto widgets = std::make_shared<MainWindowUiState>();
  GtkWindow *parent = GTK_WINDOW(gtk_window_new());
  widgets->query.entry = GTK_ENTRY(gtk_entry_new());
  gtk_window_set_child(parent, GTK_WIDGET(widgets->query.entry));

  TransactionPreview preview;
  preview.install.push_back({ "NearTree-1-1.x86_64", "NearTree", "x86_64" });
  preview.install.push_back({ "CVector-2-1.x86_64", "CVector", "x86_64" });
  preview.identify_marked_installs({ "NearTree-1-1.x86_64" });

  transaction_dialogs_show_summary_dialog(widgets.get(), preview, nullptr, nullptr);
  GtkWindow *dialog = find_summary_dialog(parent);
  REQUIRE(dialog != nullptr);
  GtkWidget *marked = find_label_with_text(GTK_WIDGET(dialog), "Marked for installation");
  GtkWidget *other = find_label_with_text(GTK_WIDGET(dialog), "Other packages to install");
  REQUIRE(marked != nullptr);
  REQUIRE(other != nullptr);
  GtkWidget *marked_section = gtk_widget_get_parent(gtk_widget_get_parent(marked));
  GtkWidget *other_section = gtk_widget_get_parent(gtk_widget_get_parent(other));
  REQUIRE(find_label_with_text(marked_section, "NearTree-1-1.x86_64") != nullptr);
  REQUIRE(find_label_with_text(marked_section, "CVector-2-1.x86_64") == nullptr);
  REQUIRE(find_label_with_text(other_section, "CVector-2-1.x86_64") != nullptr);
  REQUIRE(find_label_with_text(GTK_WIDGET(dialog), "2 packages will be installed.") != nullptr);

  gtk_window_destroy(dialog);
  g_object_run_dispose(G_OBJECT(dialog));
  g_object_unref(dialog);
  gtk_window_destroy(parent);
}

// Check the section icons as well as the headings and package labels.
TEST_CASE("Transaction summary groups resolved changes by action", "[gtk]")
{
  if (!transaction_dialog_display_available()) {
    SKIP("A GTK display is required for transaction dialog tests.");
  }

  auto widgets = std::make_shared<MainWindowUiState>();
  GtkWindow *parent = GTK_WINDOW(gtk_window_new());
  widgets->query.entry = GTK_ENTRY(gtk_entry_new());
  gtk_window_set_child(parent, GTK_WIDGET(widgets->query.entry));

  TransactionPreview preview;
  preview.resolve_warnings = "Resolver warning";
  preview.install.push_back({ "Install package", "install", "x86_64" });
  preview.upgrade.push_back({ "Upgrade package", "upgrade", "x86_64" });
  preview.downgrade.push_back({ "Downgrade package", "downgrade", "x86_64" });
  preview.reinstall.push_back({ "Reinstall package", "reinstall", "x86_64" });
  preview.remove.push_back({ "Remove package", "remove", "x86_64" });
  preview.replaced.push_back({ "Replace package", "replace", "x86_64" });

  transaction_dialogs_show_summary_dialog(widgets.get(), preview, nullptr, nullptr);
  GtkWindow *dialog = find_summary_dialog(parent);
  REQUIRE(dialog != nullptr);

  struct Section {
    const char *heading;
    const char *icon;
    const char *item;
  };
  const Section sections[] = {
    { "Warnings",
      ui_helpers_icon_name_with_fallback("dialog-warning-symbolic", "dialog-information-symbolic"),
      "Resolver warning" },
    { "To be installed",
      ui_helpers_icon_name_with_fallback("list-add-symbolic", "document-new-symbolic"),
      "Install package" },
    { "To be upgraded",
      ui_helpers_icon_name_with_fallback("software-update-available-symbolic", "view-refresh-symbolic"),
      "Upgrade package" },
    { "To be downgraded",
      ui_helpers_icon_name_with_fallback("go-down-symbolic", "pan-down-symbolic"),
      "Downgrade package" },
    { "To be reinstalled",
      ui_helpers_icon_name_with_fallback("document-revert-symbolic", "view-refresh-symbolic"),
      "Reinstall package" },
    { "To be removed",
      ui_helpers_icon_name_with_fallback("user-trash-symbolic", "list-remove-symbolic"),
      "Remove package" },
    { "To be replaced",
      ui_helpers_icon_name_with_fallback("view-refresh-symbolic", "emblem-synchronizing-symbolic"),
      "Replace package" },
  };

  for (const auto &section : sections) {
    GtkWidget *heading = find_label_with_text(GTK_WIDGET(dialog), section.heading);
    REQUIRE(heading != nullptr);
    GtkWidget *icon = gtk_widget_get_first_child(gtk_widget_get_parent(heading));
    REQUIRE(GTK_IS_IMAGE(icon));
    REQUIRE(g_strcmp0(gtk_image_get_icon_name(GTK_IMAGE(icon)), section.icon) == 0);
    REQUIRE(find_label_with_text(GTK_WIDGET(dialog), section.item) != nullptr);
  }

  REQUIRE(find_label_with_text(GTK_WIDGET(dialog), "Disk space usage will be unchanged.") != nullptr);
  REQUIRE(find_label_with_text(GTK_WIDGET(dialog), "Additional removals") == nullptr);
  REQUIRE(find_apply_button(GTK_WIDGET(dialog)) != nullptr);

  GtkWidget *outer = gtk_window_get_child(dialog);
  GtkWidget *scroller = nullptr;
  for (GtkWidget *child = gtk_widget_get_first_child(outer); child; child = gtk_widget_get_next_sibling(child)) {
    if (GTK_IS_SCROLLED_WINDOW(child)) {
      scroller = child;
      break;
    }
  }
  REQUIRE(scroller != nullptr);
  REQUIRE(gtk_scrolled_window_get_has_frame(GTK_SCROLLED_WINDOW(scroller)));
  REQUIRE_FALSE(gtk_scrolled_window_get_overlay_scrolling(GTK_SCROLLED_WINDOW(scroller)));

  GtkWidget *summary_heading_box = gtk_widget_get_next_sibling(scroller);
  REQUIRE(summary_heading_box != nullptr);
  GtkWidget *summary_heading = find_label_with_text(GTK_WIDGET(dialog), "Summary");
  REQUIRE(summary_heading != nullptr);
  REQUIRE(gtk_widget_get_parent(summary_heading) == summary_heading_box);

  gtk_window_destroy(dialog);
  g_object_run_dispose(G_OBJECT(dialog));
  g_object_unref(dialog);
  gtk_window_destroy(parent);
}

// Distinguish removals introduced by the resolver from those explicitly selected by the user.
TEST_CASE("Transaction summary identifies additional removals", "[gtk]")
{
  if (!transaction_dialog_display_available()) {
    SKIP("A GTK display is required for transaction dialog tests.");
  }

  auto widgets = std::make_shared<MainWindowUiState>();
  GtkWindow *parent = GTK_WINDOW(gtk_window_new());
  widgets->query.entry = GTK_ENTRY(gtk_entry_new());
  gtk_window_set_child(parent, GTK_WIDGET(widgets->query.entry));

  TransactionPreview preview;
  preview.remove.push_back({ "Selected package", "selected", "x86_64" });
  preview.remove.push_back({ "Additional package", "additional", "x86_64", true });
  preview.replaced.push_back({ "Replaced package", "replaced", "x86_64" });

  transaction_dialogs_show_summary_dialog(widgets.get(), preview, nullptr, nullptr);
  GtkWindow *dialog = find_summary_dialog(parent);
  REQUIRE(dialog != nullptr);
  REQUIRE(find_label_with_text(GTK_WIDGET(dialog), "To be removed") != nullptr);
  REQUIRE(find_label_with_text(GTK_WIDGET(dialog), "Selected package") != nullptr);
  REQUIRE(find_label_with_text(GTK_WIDGET(dialog), "Additional removals") != nullptr);
  REQUIRE(find_label_with_text(GTK_WIDGET(dialog), "Additional package") != nullptr);
  REQUIRE(find_label_with_text(GTK_WIDGET(dialog), "To be replaced") != nullptr);
  REQUIRE(find_label_with_text(GTK_WIDGET(dialog),
                               "This transaction also removes packages you did not mark for removal. "
                               "Review the additional removals below.") == nullptr);

  GtkWidget *selected_heading = find_label_with_text(GTK_WIDGET(dialog), "To be removed");
  GtkWidget *selected_package = find_label_with_text(GTK_WIDGET(dialog), "Selected package");
  GtkWidget *additional_heading = find_label_with_text(GTK_WIDGET(dialog), "Additional removals");
  GtkWidget *additional_package = find_label_with_text(GTK_WIDGET(dialog), "Additional package");
  GtkWidget *warning_icon = gtk_widget_get_first_child(gtk_widget_get_parent(additional_heading));
  REQUIRE(GTK_IS_IMAGE(warning_icon));
  REQUIRE(g_strcmp0(gtk_image_get_icon_name(GTK_IMAGE(warning_icon)),
                    ui_helpers_icon_name_with_fallback("dialog-warning-symbolic", "dialog-information-symbolic")) == 0);

  GtkWidget *selected_section = gtk_widget_get_parent(gtk_widget_get_parent(selected_heading));
  GtkWidget *additional_section = gtk_widget_get_parent(gtk_widget_get_parent(additional_heading));
  REQUIRE(gtk_widget_get_parent(gtk_widget_get_parent(selected_package)) == selected_section);
  REQUIRE(gtk_widget_get_parent(gtk_widget_get_parent(additional_package)) == additional_section);
  REQUIRE(selected_section != additional_section);

  gtk_window_destroy(dialog);
  g_object_run_dispose(G_OBJECT(dialog));
  g_object_unref(dialog);
  gtk_window_destroy(parent);
}

TEST_CASE("Transaction progress shows the appropriate heading", "[gtk]")
{
  if (!transaction_dialog_display_available()) {
    SKIP("A GTK display is required for transaction dialog tests.");
  }

  auto widgets = std::make_shared<MainWindowUiState>();
  GtkWindow *parent = GTK_WINDOW(gtk_window_new());
  widgets->query.entry = GTK_ENTRY(gtk_entry_new());
  gtk_window_set_child(parent, GTK_WIDGET(widgets->query.entry));

  size_t pending_count = 0;
  bool offline = false;
  const char *expected = "Applying package transaction";

  SECTION("no explicit marks")
  {
  }
  SECTION("one pending change")
  {
    pending_count = 1;
    expected = "Applying 1 pending package change";
  }
  SECTION("multiple pending changes")
  {
    pending_count = 2;
    expected = "Applying 2 pending package changes";
  }
  SECTION("offline changes")
  {
    pending_count = 2;
    offline = true;
    expected = "Preparing changes for reboot";
  }

  transaction_progress_create_window(widgets.get(), pending_count, offline);
  GtkWindow *dialog = find_summary_dialog(parent);
  REQUIRE(dialog != nullptr);
  REQUIRE(find_label_with_text(GTK_WIDGET(dialog), expected) != nullptr);
  gtk_window_destroy(dialog);
  g_object_run_dispose(G_OBJECT(dialog));
  g_object_unref(dialog);
  gtk_window_destroy(parent);
}

// Successful offline preparation does not mean the packages have been installed.
TEST_CASE("Offline progress completion reports readiness for reboot", "[gtk]")
{
  if (!transaction_dialog_display_available()) {
    SKIP("A GTK display is required for transaction dialog tests.");
  }
  auto widgets = std::make_shared<MainWindowUiState>();
  GtkWindow *parent = GTK_WINDOW(gtk_window_new());
  widgets->query.entry = GTK_ENTRY(gtk_entry_new());
  gtk_window_set_child(parent, GTK_WIDGET(widgets->query.entry));
  auto *progress = transaction_progress_create_window(widgets.get(), 2, true);
  GtkWindow *dialog = find_summary_dialog(parent);
  REQUIRE(dialog != nullptr);
  transaction_progress_finish(progress, true, "");
  REQUIRE(std::string(gtk_window_get_title(dialog)) == "Ready for Reboot");
  gtk_window_destroy(dialog);
  g_object_run_dispose(G_OBJECT(dialog));
  g_object_unref(dialog);
  gtk_window_destroy(parent);
}

static GtkWidget *
find_button_with_label(GtkWidget *widget, const char *label)
{
  if (GTK_IS_BUTTON(widget) && g_strcmp0(gtk_button_get_label(GTK_BUTTON(widget)), label) == 0) {
    return widget;
  }
  for (GtkWidget *child = gtk_widget_get_first_child(widget); child; child = gtk_widget_get_next_sibling(child)) {
    if (GtkWidget *button = find_button_with_label(child, label)) {
      return button;
    }
  }
  return nullptr;
}

TEST_CASE("Discard requires confirmation and preserves the transaction lock", "[gtk]")
{
  if (!transaction_dialog_display_available()) {
    SKIP("A GTK display is required for transaction dialog tests.");
  }
  auto widgets = std::make_shared<MainWindowUiState>();
  GtkWindow *parent = GTK_WINDOW(gtk_window_new());
  widgets->query.entry = GTK_ENTRY(gtk_entry_new());
  gtk_window_set_child(parent, GTK_WIDGET(widgets->query.entry));
  transaction_dialogs_confirm_discard(
      widgets.get(), +[](MainWindowUiState *widgets) { widgets->transaction_state.apply_in_progress = true; });
  GtkWindow *dialog = find_summary_dialog(parent);
  REQUIRE(dialog != nullptr);
  REQUIRE_FALSE(widgets->transaction_state.apply_in_progress);
  REQUIRE(widgets->transaction_state.confirmation_dialog_open);
  REQUIRE_FALSE(gtk_widget_is_sensitive(GTK_WIDGET(parent)));
  GtkWidget *cancel = find_button_with_label(GTK_WIDGET(dialog), "Cancel");
  GtkWidget *discard = find_button_with_label(GTK_WIDGET(dialog), "Discard");
  REQUIRE(cancel != nullptr);
  REQUIRE(discard != nullptr);
  REQUIRE(gtk_window_get_focus(dialog) == cancel);
  REQUIRE(gtk_widget_has_css_class(discard, "destructive-action"));

  SECTION("cancel")
  {
    g_signal_emit_by_name(cancel, "clicked");
    g_object_run_dispose(G_OBJECT(dialog));
    REQUIRE_FALSE(widgets->transaction_state.apply_in_progress);
    REQUIRE(gtk_widget_is_sensitive(GTK_WIDGET(parent)));
  }
  SECTION("confirm")
  {
    g_signal_emit_by_name(discard, "clicked");
    g_object_run_dispose(G_OBJECT(dialog));
    REQUIRE(widgets->transaction_state.apply_in_progress);
    REQUIRE_FALSE(gtk_widget_is_sensitive(GTK_WIDGET(parent)));
  }
  SECTION("close dialog")
  {
    gtk_window_destroy(dialog);
    g_object_run_dispose(G_OBJECT(dialog));
    REQUIRE_FALSE(widgets->transaction_state.apply_in_progress);
    REQUIRE(gtk_widget_is_sensitive(GTK_WIDGET(parent)));
  }
  REQUIRE_FALSE(widgets->transaction_state.confirmation_dialog_open);
  g_object_unref(dialog);
  gtk_window_destroy(parent);
}

// Empty user IDs must not introduce blank lines between the supplied identities.
TEST_CASE("Repository signing-key details preserve key identity", "[transaction-key]")
{
  TransactionKeyImportRequest request;
  request.key_id = "01234567";
  request.fingerprint = "ABCD 1234 EFGH 5678";
  request.user_ids = { "", "Example Repository <repo@example.org>", "", "Second Maintainer <maint@example.org>" };
  request.key_url = "https://example.org/repo/key.asc";

  std::string details = transaction_key_dialog_details_text(request);
  REQUIRE(details.find("01234567") != std::string::npos);
  REQUIRE(details.find("ABCD 1234 EFGH 5678") != std::string::npos);
  REQUIRE(details.find("Example Repository <repo@example.org>\nSecond Maintainer <maint@example.org>") !=
          std::string::npos);
  REQUIRE(details.find("https://example.org/repo/key.asc") != std::string::npos);

  TransactionKeyImportRequest empty;
  std::string no_identity = transaction_key_dialog_details_text(empty);
  REQUIRE(no_identity.find("01234567") == std::string::npos);
  REQUIRE(no_identity.find("repo@example.org") == std::string::npos);
}

// Reject prior cancellation without requiring a GTK display.
TEST_CASE("Repository signing-key confirmation rejects prior cancellation", "[transaction-key]")
{
  auto widgets = std::make_shared<MainWindowUiState>();
  TransactionKeyImportRequest request;
  GCancellable *cancel = g_cancellable_new();
  g_cancellable_cancel(cancel);
  REQUIRE_FALSE(transaction_dialogs_confirm_key_import(widgets.get(), request, cancel));
  g_object_unref(cancel);
}
