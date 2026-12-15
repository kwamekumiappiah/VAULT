#include <cstdlib>
#include <iostream>

#include <QApplication>
#include <QtGlobal>
#include <sodium.h>
#include <sqlite3.h>

#include "ui/main_window.h"

int main(int argc, char* argv[]) {
    std::cout << "VAULT starting...\n";

    if (sodium_init() < 0) {
        std::cerr << "Error: libsodium failed to initialize\n";
        return EXIT_FAILURE;
    }

    std::cout << "Qt:        " << qVersion() << '\n';
    std::cout << "libsodium: " << sodium_version_string() << '\n';
    std::cout << "SQLite:    " << sqlite3_libversion() << std::endl;

    QApplication app(argc, argv);

    MainWindow window;
    // window.show();

    return app.exec();
}
