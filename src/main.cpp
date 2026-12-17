#include <cstdlib>
#include <iostream>

#include <QApplication>

#include "core/init.h"
#include "ui/app_window.h"
#include "ui/theme.h"

int main(int argc, char* argv[]) {
    // Nothing is printed on a normal start; this error is the only console output.
    if (!vault::core::initialize()) {
        std::cerr << "Error: libsodium failed to initialize\n";
        return EXIT_FAILURE;
    }

    QApplication app(argc, argv);
    vault::ui::applyTheme(app);

    vault::ui::AppWindow window;
    window.showMaximized();  // opens filling the screen; Restore gives the normal size

    return app.exec();
}
