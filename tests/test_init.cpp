#include "check.h"
#include "core/init.h"

int main() {
    CHECK(vault::core::initialize());
    CHECK(vault::core::initialize());              // calling it twice must be safe
    CHECK(!vault::core::sodium_version().empty());
    CHECK(!vault::core::sqlite_version().empty());
    return vault::test::result();
}
