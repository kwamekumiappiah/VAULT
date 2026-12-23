# Tests are plain C++ (no Qt), so don't run Qt's MOC on them.
# This variable only applies to targets in this folder.
set(CMAKE_AUTOMOC OFF)

# One test program per name: tests/test_<name>.cpp, registered as core.<name>.
set(VAULT_TESTS init entry_filter demo_data clipboard_countdown text_template url vault_stats categories entry_list entry_edit search password_generator password_basics strength settings master_password record_format storage crypto vault_session vault_audit recovery_code site_icon banner_colours vault_backup csv transfer preferences history command_search)

foreach(name IN LISTS VAULT_TESTS)
  add_executable(test_${name} test_${name}.cpp)
  target_compile_options(test_${name} PRIVATE ${VAULT_WARNING_FLAGS})
  target_link_libraries(test_${name} PRIVATE vault_core)
  add_test(NAME core.${name} COMMAND test_${name})
endforeach()

# The strength test reads the real bundled lists, from the source tree.
target_compile_definitions(test_strength PRIVATE VAULT_SOURCE_DIR="${PROJECT_SOURCE_DIR}")

# The storage test builds a version-1 (M14) file by hand to check the upgrade, so it talks to
# SQLite directly. SQLite is already a dependency of vault_core; this adds nothing new.
target_link_libraries(test_storage PRIVATE SQLite3::SQLite3)
