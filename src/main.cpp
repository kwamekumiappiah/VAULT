#include <cstdlib>
#include <iostream>

#include <QApplication>
#include <QtGlobal>

#include "core/init.h"
#include "ui/app_window.h"
#include "ui/theme.h"

int main(int argc, char* argv[]) {
    std::cout << "VAULT starting...\n";

    if (!vault::core::initialize()) {
        std::cerr << "Error: libsodium failed to initialize\n";
        return EXIT_FAILURE;
    }

    std::cout << "Qt:        " << qVersion() << '\n';
    std::cout << "libsodium: " << vault::core::sodium_version() << '\n';
    std::cout << "SQLite:    " << vault::core::sqlite_version() << std::endl;

    QApplication app(argc, argv);
    vault::ui::applyDarkTheme(app);

    vault::ui::AppWindow window;
    window.show();

    return app.exec();
}
