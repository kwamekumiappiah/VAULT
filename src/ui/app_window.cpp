#include "ui/app_window.h"

#include <QStackedWidget>

#include "ui/screens/unlock_screen.h"
#include "ui/screens/vault_screen.h"

namespace vault::ui {

AppWindow::AppWindow(QWidget* parent) : QMainWindow(parent) {
    stack_ = new QStackedWidget(this);
    unlockScreen_ = new UnlockScreen(stack_);
    vaultScreen_ = new VaultScreen(stack_);
    stack_->addWidget(unlockScreen_);
    stack_->addWidget(vaultScreen_);
    setCentralWidget(stack_);

    setWindowTitle("VAULT");
    resize(1000, 640);

    connect(unlockScreen_, &UnlockScreen::unlockRequested, this, &AppWindow::showVault);
    connect(vaultScreen_, &VaultScreen::lockRequested, this, &AppWindow::lock);

    lock();  // the app always starts locked
}

void AppWindow::showVault() {
    stack_->setCurrentWidget(vaultScreen_);
}

void AppWindow::lock() {
    vaultScreen_->clearSensitiveData();  // clear first, then hide
    unlockScreen_->reset();
    stack_->setCurrentWidget(unlockScreen_);
}

}  // namespace vault::ui
