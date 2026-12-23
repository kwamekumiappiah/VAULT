cmake_minimum_required(VERSION 3.20)
project(Vault VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Warning flags shared by every target in this project.
set(VAULT_WARNING_FLAGS -Wall -Wextra -Wpedantic)

# --- Dependencies ---
find_package(Qt6 COMPONENTS Widgets Svg Network LinguistTools)
if(NOT Qt6Widgets_FOUND)
  message(FATAL_ERROR "Qt 6 Widgets not found. Install it with: pacman -S mingw-w64-ucrt-x86_64-qt6-base")
endif()
if(NOT Qt6Svg_FOUND)
  message(FATAL_ERROR "Qt 6 Svg not found. Install it with: pacman -S mingw-w64-ucrt-x86_64-qt6-svg")
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(SODIUM IMPORTED_TARGET libsodium)
if(NOT SODIUM_FOUND)
  message(FATAL_ERROR "libsodium not found. Install it with: pacman -S mingw-w64-ucrt-x86_64-libsodium")
endif()

find_package(SQLite3)
if(NOT SQLite3_FOUND)
  message(FATAL_ERROR "SQLite3 not found. Install it with: pacman -S mingw-w64-ucrt-x86_64-sqlite3")
endif()

# --- Core library: plain C++17, libsodium, SQLite. No Qt. ---
add_library(vault_core STATIC
  src/core/entry.h
  src/core/init.h
  src/core/init.cpp
  src/core/demo_data.h
  src/core/demo_data.cpp
  src/core/entry_filter.h
  src/core/entry_filter.cpp
  src/core/clipboard_countdown.h
  src/core/clipboard_countdown.cpp
  src/core/text_template.h
  src/core/text_template.cpp
  src/core/url.h
  src/core/url.cpp
  src/core/vault_stats.h
  src/core/vault_stats.cpp
  src/core/categories.h
  src/core/categories.cpp
  src/core/entry_list.h
  src/core/entry_list.cpp
  src/core/search.h
  src/core/search.cpp
  src/core/password_generator.h
  src/core/password_generator.cpp
  src/core/password_basics.h
  src/core/password_basics.cpp
  src/core/strength.h
  src/core/strength.cpp
  src/core/settings.h
  src/core/settings.cpp
  src/core/master_password.h
  src/core/master_password.cpp
  src/core/auto_lock.h
  src/core/auto_lock.cpp
  src/core/text_rules.h
  src/core/text_rules.cpp
  src/core/entry_edit.h
  src/core/entry_edit.cpp
  src/core/secret_bytes.h
  src/core/secret_bytes.cpp
  src/core/record_format.h
  src/core/record_format.cpp
  src/core/storage.h
  src/core/storage.cpp
  src/core/crypto.h
  src/core/crypto.cpp
  src/core/vault_file.h
  src/core/vault_file.cpp
  src/core/history.h
  src/core/history.cpp
  src/core/command_search.h
  src/core/command_search.cpp
  src/core/preferences.h
  src/core/preferences.cpp
  src/core/csv.h
  src/core/csv.cpp
  src/core/transfer.h
  src/core/transfer.cpp
  src/core/vault_session.h
  src/core/vault_session.cpp
  src/core/vault_audit.h
  src/core/vault_audit.cpp
  src/core/recovery_code.h
  src/core/recovery_code.cpp
  src/core/site_icon.h
  src/core/site_icon.cpp
  src/core/banner_colours.h
  src/core/banner_colours.cpp
)
target_include_directories(vault_core PUBLIC src)
target_compile_options(vault_core PRIVATE ${VAULT_WARNING_FLAGS})
target_link_libraries(vault_core PRIVATE PkgConfig::SODIUM SQLite3::SQLite3)

# --- App: Qt Widgets UI, links the core ---
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)  # packs files listed in .qrc resource files into the executable

add_executable(vault
  src/main.cpp
  resources/resources.qrc
  src/ui/app_window.h
  src/ui/app_window.cpp
  src/ui/palette.h
  src/ui/palette.cpp
  src/ui/typography.h
  src/ui/layout_metrics.h
  src/ui/glass.h
  src/ui/glass.cpp
  src/ui/motion.h
  src/ui/motion.cpp
  src/ui/icons.h
  src/ui/icons.cpp
  src/ui/painting.h
  src/ui/painting.cpp
  src/ui/theme.h
  src/ui/theme.cpp
  src/ui/tray.h
  src/ui/tray.cpp
  src/ui/single_instance.h
  src/ui/single_instance.cpp
  src/ui/widgets/title_bar.h
  src/ui/widgets/title_bar.cpp
  src/ui/native_window.h
  src/ui/native_window.cpp
  src/ui/dialogs/dialog_frame.h
  src/ui/dialogs/dialog_frame.cpp
  src/ui/dialogs/category_dialog.h
  src/ui/dialogs/category_dialog.cpp
  src/ui/dialogs/icon_catalog.h
  src/ui/dialogs/icon_catalog.cpp
  src/ui/dialogs/confirm_dialog.h
  src/ui/dialogs/confirm_dialog.cpp
  src/ui/dialogs/recovery_key_dialog.h
  src/ui/dialogs/recovery_key_dialog.cpp
  src/ui/dialogs/export_dialog.h
  src/ui/dialogs/export_dialog.cpp
  src/ui/dialogs/import_dialog.h
  src/ui/dialogs/import_dialog.cpp
  src/ui/dialogs/backups_dialog.h
  src/ui/dialogs/backups_dialog.cpp
  src/ui/dialogs/restore_backup_dialog.h
  src/ui/dialogs/restore_backup_dialog.cpp
  src/ui/dialogs/delete_category_dialog.h
  src/ui/dialogs/delete_item_dialog.h
  src/ui/dialogs/delete_item_dialog.cpp
  src/ui/dialogs/delete_category_dialog.cpp
  src/ui/widgets/row_layout.h
  src/ui/widgets/row_layout.cpp
  src/ui/widgets/sidebar.h
  src/ui/widgets/sidebar.cpp
  src/ui/widgets/status_card.h
  src/ui/widgets/status_card.cpp
  src/ui/entry_list_model.h
  src/ui/entry_list_model.cpp
  src/ui/widgets/entry_detail.h
  src/ui/widgets/entry_detail.cpp
  src/ui/widgets/field_card.h
  src/ui/widgets/field_card.cpp
  src/ui/widgets/halo_label.h
  src/ui/widgets/halo_label.cpp
  src/ui/text.h
  src/ui/text.cpp
  src/ui/language.h
  src/ui/language.cpp
  src/ui/widgets/security_tab.h
  src/ui/widgets/security_tab.cpp
  src/ui/widgets/activity_tab.h
  src/ui/widgets/activity_tab.cpp
  src/ui/widgets/detail_welcome.h
  src/ui/widgets/detail_welcome.cpp
  src/ui/widgets/entry_editor.h
  src/ui/widgets/entry_editor.cpp
  src/ui/widgets/tag_input.h
  src/ui/widgets/tag_input.cpp
  src/ui/widgets/toast.h
  src/ui/widgets/toast.cpp
  src/ui/widgets/command_palette.h
  src/ui/widgets/command_palette.cpp
  src/ui/widgets/filter_bar.h
  src/ui/widgets/filter_bar.cpp
  src/ui/widgets/filter_dropdown.h
  src/ui/widgets/filter_dropdown.cpp
  src/ui/widgets/elided_label.h
  src/ui/widgets/flow_box.h
  src/ui/widgets/search_options.h
  src/ui/widgets/search_options.cpp
  src/ui/widgets/countdown_bar.h
  src/ui/widgets/countdown_bar.cpp
  src/ui/widgets/entry_row_delegate.h
  src/ui/widgets/entry_row_delegate.cpp
  src/ui/widgets/overlay_scroll_bar.h
  src/ui/widgets/overlay_scroll_bar.cpp
  src/ui/widgets/ambient_background.h
  src/ui/widgets/ambient_background.cpp
  src/ui/services/clipboard_guard.h
  src/ui/services/clipboard_guard.cpp
  src/ui/services/site_icon_service.h
  src/ui/services/site_icon_service.cpp
  src/ui/widgets/entry_icon_label.h
  src/ui/widgets/entry_icon_label.cpp
  src/ui/widgets/item_banner.h
  src/ui/widgets/item_banner.cpp
  src/ui/screens/unlock_screen.h
  src/ui/screens/unlock_screen.cpp
  src/ui/screens/setup_screen.h
  src/ui/screens/setup_screen.cpp
  src/ui/caps_lock.h
  src/ui/caps_lock.cpp
  src/ui/master_input.h
  src/ui/master_input.cpp
  src/ui/dialogs/change_master_dialog.h
  src/ui/dialogs/change_master_dialog.cpp
  src/ui/widgets/selection_panel.h
  src/ui/widgets/selection_panel.cpp
  src/ui/widgets/dashboard_cards.h
  src/ui/widgets/dashboard_cards.cpp
  src/ui/screens/security_page.h
  src/ui/screens/security_page.cpp
  src/ui/widgets/security_cards.h
  src/ui/widgets/security_cards.cpp
  src/ui/screens/vault_screen.h
  src/ui/screens/vault_screen.cpp
  src/ui/screens/generator_page.h
  src/ui/screens/generator_page.cpp
  src/ui/dialogs/item_picker.h
  src/ui/dialogs/item_picker.cpp
  src/ui/generator_support.h
  src/ui/generator_support.cpp
  src/ui/widgets/generator_popover.h
  src/ui/widgets/generator_popover.cpp
  src/ui/screens/settings_page.h
  src/ui/screens/settings_page.cpp
  src/ui/widgets/toggle_switch.h
  src/ui/widgets/toggle_switch.cpp
)
target_include_directories(vault PRIVATE src)
# The version from project() above, shown on Settings > About.
target_compile_definitions(vault PRIVATE VAULT_VERSION="${PROJECT_VERSION}")
target_compile_options(vault PRIVATE ${VAULT_WARNING_FLAGS})
target_link_libraries(vault PRIVATE Qt6::Widgets Qt6::Svg Qt6::Network vault_core)
if(WIN32)
  # I1: the icon and version details inside vault.exe (resources/vault.rc.in).
  enable_language(RC)
  set(VAULT_ICON_PATH "${CMAKE_CURRENT_SOURCE_DIR}/resources/vault.ico")
  configure_file(resources/vault.rc.in "${CMAKE_CURRENT_BINARY_DIR}/vault.rc" @ONLY)
  target_sources(vault PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/vault.rc")
  # A windowed program, in every build: no console window opens with it. (It prints nothing;
  # developers' warnings go to qWarning, which a debugger shows.)
  set_target_properties(vault PROPERTIES WIN32_EXECUTABLE ON)
  # dwmapi is part of Windows (nothing to install); used to round the frameless window's corners.
  target_link_libraries(vault PRIVATE dwmapi)
  # wtsapi32 is part of Windows too: tells VAULT when Windows locks ("Lock with Windows", M12).
  target_link_libraries(vault PRIVATE wtsapi32)
endif()

# --- Languages (L3) ---
# lupdate collects every Text::tr("...") of the UI and every QT_TRANSLATE_NOOP("Text", "...") of
# the core into translations/vault_<code>.ts (edit them with Qt Linguist); lrelease turns them into
# .qm files built into VAULT under :/i18n/. vault_en.ts holds only English singular/plural forms.
#   Update the .ts files after changing text:  cmake --build build --target update_translations
# Not C++: lupdate would try to read them as code.
set_source_files_properties(resources/resources.qrc "${CMAKE_CURRENT_BINARY_DIR}/vault.rc"
  PROPERTIES QT_EXCLUDE_FROM_TRANSLATION ON)
qt_add_translations(TARGETS vault
  SOURCE_TARGETS vault vault_core
  TS_FILES
    translations/vault_fr.ts
    translations/vault_es.ts
    translations/vault_de.ts
    translations/vault_pt.ts
  PLURALS_TS_FILE translations/vault_en.ts
  RESOURCE_PREFIX /i18n
  LUPDATE_OPTIONS -no-obsolete -locations none)

# --- Tests ---
enable_testing()
add_subdirectory(tests)
# L3: every finished language translates every text (add a language here once it is translated).
add_test(NAME translations_complete
  COMMAND ${CMAKE_COMMAND}
    "-DTS_FILES=${CMAKE_SOURCE_DIR}/translations/vault_en.ts;${CMAKE_SOURCE_DIR}/translations/vault_fr.ts;${CMAKE_SOURCE_DIR}/translations/vault_es.ts;${CMAKE_SOURCE_DIR}/translations/vault_de.ts;${CMAKE_SOURCE_DIR}/translations/vault_pt.ts"
    -P ${CMAKE_SOURCE_DIR}/tests/check_translations.cmake)
