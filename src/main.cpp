#include <cstdlib>
#include <iostream>

#include <QtGlobal>
#include <sodium.h>
#include <sqlite3.h>

int main() {
    std::cout << "VAULT starting...\n";

    if (sodium_init() < 0) {
        std::cerr << "Error: libsodium failed to initialize\n";
        return EXIT_FAILURE;
    }

    std::cout << "Qt:        " << qVersion() << '\n';
    std::cout << "libsodium: " << sodium_version_string() << '\n';
    std::cout << "SQLite:    " << sqlite3_libversion() << '\n';
    return EXIT_SUCCESS;
}
