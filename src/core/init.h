#pragma once

#include <string>

namespace vault::core {

// Prepares the core libraries (libsodium). Call once at startup before any other
// vault::core function. Safe to call more than once. Returns false on failure.
[[nodiscard]] bool initialize();

std::string sodium_version();   // e.g. "1.0.22"
std::string sqlite_version();   // e.g. "3.54.1"

}  // namespace vault::core
