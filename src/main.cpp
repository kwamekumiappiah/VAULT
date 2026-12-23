#include <cstdlib>

#include <QApplication>
#include <QIcon>
#include <QMessageBox>

#include "core/init.h"
#include "ui/app_window.h"
#include "ui/language.h"
#include "ui/single_instance.h"
#include "ui/theme.h"
#include "ui/tray.h"

int main(int argc, char* argv[]) {
    // VAULT is a windowed program (no console, I1): it never prints. The one start-up error is a message box.
    QApplication app(argc, argv);
    if (!vault::core::initialize()) {
        QMessageBox::critical(nullptr, "VAULT", "VAULT can't start: its encryption library (libsodium) failed to load.");
        return EXIT_FAILURE;
    }
    QApplication::setWindowIcon(QIcon(":/vault.ico"));  // the window and the taskbar
    // One VAULT at a time (I1): a second start brings the first one forward instead.
    vault::ui::SingleInstance instance;
    // Restart now (L3): the VAULT that started this one is closing; wait for it.
    const bool restarted = QApplication::arguments().contains(QStringLiteral("--restarted"));
    if (!instance.claim(restarted ? 10000 : 0)) {
        return EXIT_SUCCESS;
    }
    // L3: the chosen language, before any window is made.
    vault::ui::installLanguage(app, vault::ui::defaultPreferencesPath());
    vault::ui::applyTheme(app);
    // Start with Windows on, but naming another vault.exe (an older copy, or before installing):
    // point it at this one.
    vault::ui::followStartWithWindows();

    vault::ui::AppWindow window;
    QObject::connect(&instance, &vault::ui::SingleInstance::activateRequested, &window,
                     &vault::ui::AppWindow::bringToFront);
    // Started by Windows (Start VAULT with Windows) with "Start minimized": only the tray icon.
    window.startUp(QApplication::arguments().contains(vault::ui::kAutostartArgument));

    return app.exec();
}
