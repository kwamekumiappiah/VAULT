#include "ui/app_window.h"

#include <QApplication>
#include <QStackedWidget>
#include <QVBoxLayout>

#include "core/demo_data.h"
#include "ui/screens/unlock_screen.h"
#include "ui/screens/vault_screen.h"
#include "ui/services/clipboard_guard.h"
#include "ui/widgets/toast.h"

namespace vault::ui {

AppWindow::AppWindow(QWidget* parent) : QMainWindow(parent) {
    // The screen stack fills the central area; the toast floats on top of it
    // (it is not in the layout, so showing it never moves anything).
    auto* central = new QWidget(this);
    stack_ = new QStackedWidget(central);
    unlockScreen_ = new UnlockScreen(stack_);
    vaultScreen_ = new VaultScreen(stack_);
    stack_->addWidget(unlockScreen_);
    stack_->addWidget(vaultScreen_);

    auto* layout = new QVBoxLayout(central);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(stack_);
    setCentralWidget(central);

    toast_ = new Toast(central);

    setWindowTitle("VAULT");
    resize(1000, 640);

    clipboard_ = new ClipboardGuard(this);

    connect(unlockScreen_, &UnlockScreen::unlockRequested, this, &AppWindow::showVault);
    connect(vaultScreen_, &VaultScreen::lockRequested, this, &AppWindow::lock);
    connect(vaultScreen_, &VaultScreen::copyRequested, this, &AppWindow::onCopyRequested);

    connect(clipboard_, &ClipboardGuard::countdownStarted, toast_, &Toast::startCountdown);
    connect(clipboard_, &ClipboardGuard::countdownTick, this, [this](int secondsLeft) {
        toast_->setCountdownText(QString("Password copied. Clipboard clears in %1 s.").arg(secondsLeft));
    });
    connect(clipboard_, &ClipboardGuard::cleared, this, [this] { toast_->showMessage("Clipboard cleared."); });
    connect(clipboard_, &ClipboardGuard::cancelled, toast_, &Toast::dismiss);
    connect(qApp, &QCoreApplication::aboutToQuit, clipboard_, &ClipboardGuard::clearNow);

    // Switching to another app or minimizing VAULT hides a revealed password at once.
    connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
        if (state != Qt::ApplicationActive) {
            vaultScreen_->hideRevealedPassword();
        }
    });

    lock();  // the app always starts locked
}

void AppWindow::showVault() {
    // TEMPORARY: demo data until real storage and unlock (M14/M16).
    vaultScreen_->loadVault(core::demo_categories(), core::demo_entries());
    stack_->setCurrentWidget(vaultScreen_);
}

void AppWindow::lock() {
    clipboard_->clearNow();              // wipe a pending password first
    vaultScreen_->clearSensitiveData();  // clear first, then hide
    unlockScreen_->reset();
    stack_->setCurrentWidget(unlockScreen_);
}

void AppWindow::onCopyRequested(const QString& text, bool sensitive, const QString& what) {
    clipboard_->copy(text, sensitive);
    if (!sensitive) {
        toast_->showMessage(what + " copied.");
    }
}

}  // namespace vault::ui
