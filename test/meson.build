# SPDX-License-Identifier: MIT
# Fedora ships Catch2 v3 as the catch-devel package, which provides
# pkgconfig(catch2-with-main).
catch2_dep = dependency('catch2-with-main')
gio_dep = dependency('gio-2.0')

dnfui_tests = executable(
  'dnfui-tests',
  files(
    'unit/test_base_manager.cpp',
    'unit/test_installed_state.cpp',
    'unit/test_package_details.cpp',
    'unit/test_package_queries.cpp',
    'unit/test_config.cpp',
    'unit/test_process_resources.cpp',
    'unit/test_system_info.cpp',
    'unit/test_widget_tasks.cpp',
    'unit/test_ui_helpers.cpp',
    'unit/test_main_window_layout.cpp',
    'unit/test_dnf5daemon_client.cpp',
    'unit/test_offline.cpp',
    'unit/test_offline_transaction.cpp',
    'unit/test_pending_transaction_action_rows.cpp',
    'unit/test_package_table_sort.cpp',
    'unit/test_package_table_view.cpp',
    'unit/test_package_table_status.cpp',
    'unit/test_package_table_upgrade_rows.cpp',
    'unit/test_package_table_export.cpp',
    'unit/test_package_query_cache.cpp',
    'unit/test_package_query_view.cpp',
    'unit/test_pending_transaction_request.cpp',
    'unit/test_failed_apply_refresh_state.cpp',
    'unit/test_search.cpp',
    'unit/test_daemon_upgrade_state.cpp',
    'unit/test_transaction_request.cpp',
    'unit/test_transaction_dialogs.cpp',
    'unit/test_transaction_history.cpp',
    'unit/test_repository_service_client.cpp',
    'unit/test_repository_apply_feedback.cpp',
    'unit/test_repository_apply_model.cpp',
    'unit/test_repository_apply_operation.cpp',
  ) + backend_sources + daemon_client_sources + repository_client_sources + files(
    '../src/i18n.cpp',
    '../src/config.cpp',
    '../src/ui/diagnostics/process_resources.cpp',
    '../src/ui/diagnostics/system_info.cpp',
    '../src/ui/common/ui_helpers.cpp',
    '../src/ui/common/widgets.cpp',
    '../src/ui/details/package_details_state.cpp',
    '../src/ui/details/package_details_view.cpp',
    '../src/ui/history/transaction_history_filters.cpp',
    '../src/ui/repository/repository_apply_feedback.cpp',
    '../src/ui/repository/repository_apply_model.cpp',
    '../src/ui/repository/repository_apply_operation.cpp',
    '../src/upgrade/daemon_upgrade_state.cpp',
    '../src/ui/transaction/pending_transaction_action_rows.cpp',
    '../src/ui/transaction/pending_transaction_buttons.cpp',
    '../src/ui/window/main_window_layout.cpp',
    '../src/ui/window/window_action_availability.cpp',
    '../src/ui/package_table/package_table_columns.cpp',
    '../src/ui/package_table/package_table_export_csv.cpp',
    '../src/ui/package_table/package_table_model.cpp',
    '../src/ui/package_table/package_table_sort.cpp',
    '../src/ui/package_table/package_table_view.cpp',
    '../src/ui/package_table/package_table_status.cpp',
    '../src/ui/package_table/package_table_upgrade_rows.cpp',
    '../src/ui/package_query/package_query_cache.cpp',
    '../src/ui/package_query/package_query_view.cpp',
    '../src/ui/transaction/pending_transaction_request.cpp',
    '../src/ui/transaction/failed_apply_refresh_state.cpp',
    '../src/ui/transaction/transaction_dialogs.cpp',
    '../src/ui/transaction/transaction_key_dialog.cpp',
    '../src/ui/transaction/transaction_progress.cpp',
  ),
  include_directories: src_inc,
  dependencies: [
    libdnf5_dep,
    gio_dep,
    gtk4_dep,
    catch2_dep,
  ],
  cpp_args: [
    '-DDNFUI_BUILD_TESTS=1',
    '-DDNFUI_TEST_PROVIDER_REPO="@0@/test/fixtures/provider_repo"'.format(meson.project_source_root()),
  ],
)

# BaseManager cases use private repository caches and can run alongside host-backed cases.
test(
  'dnfui-tests',
  dnfui_tests,
  args: ['--filenames-as-tags', '~[#test_base_manager]~[dnf5daemon]'],
  timeout: 120,
)
test(
  'dnfui-base-manager-tests',
  dnfui_tests,
  args: ['--filenames-as-tags', '[#test_base_manager]~[dnf5daemon]'],
  timeout: 120,
)

# Opt-in daemon cases may write to the real RPM database or repository configuration.
test(
  'dnfui-daemon-tests',
  dnfui_tests,
  args: ['[dnf5daemon]', '--allow-running-no-tests'],
  is_parallel: false,
  timeout: 120,
)

dnfui_color_scheme_tests = executable(
  'dnfui-color-scheme-tests',
  files(
    'unit/test_color_scheme.cpp',
    '../src/ui/common/color_scheme.cpp',
  ),
  include_directories: src_inc,
  dependencies: [gtk4_dep, catch2_dep],
)

test(
  'dnfui-color-scheme-tests',
  dnfui_color_scheme_tests,
  args: ['--allow-running-no-tests'],
  env: [
    'GSETTINGS_BACKEND=memory',
    'XDG_CURRENT_DESKTOP=GNOME',
    'GTK_THEME=',
    'GTK_A11Y=none',
  ],
  timeout: 15,
)
