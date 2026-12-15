# Tests are plain C++ (no Qt), so don't run Qt's MOC on them.
# This variable only applies to targets in this folder.
set(CMAKE_AUTOMOC OFF)

add_executable(test_init test_init.cpp)
target_compile_options(test_init PRIVATE ${VAULT_WARNING_FLAGS})
target_link_libraries(test_init PRIVATE vault_core)
add_test(NAME core.init COMMAND test_init)
