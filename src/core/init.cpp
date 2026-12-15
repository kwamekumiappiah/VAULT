#include "core/init.h"

#include <sodium.h>
#include <sqlite3.h>

namespace vault::core {

bool initialize() {
    // sodium_init(): 0 = initialized now, 1 = already initialized, -1 = failure.
    return sodium_init() >= 0;
}

std::string sodium_version() { return sodium_version_string(); }
std::string sqlite_version() { return sqlite3_libversion(); }

}  // namespace vault::core
