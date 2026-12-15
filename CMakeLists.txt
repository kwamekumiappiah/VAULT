cmake_minimum_required(VERSION 3.20)
project(Vault VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# --- Dependencies ---
find_package(Qt6 COMPONENTS Widgets)
if(NOT Qt6Widgets_FOUND)
  message(FATAL_ERROR "Qt 6 Widgets not found. Install it with: pacman -S mingw-w64-ucrt-x86_64-qt6-base")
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

# --- Program ---
set(CMAKE_AUTOMOC ON)

add_executable(vault
  src/main.cpp
  src/ui/main_window.h
  src/ui/main_window.cpp
)
target_include_directories(vault PRIVATE src)
target_compile_options(vault PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(vault PRIVATE Qt6::Widgets PkgConfig::SODIUM SQLite3::SQLite3)
