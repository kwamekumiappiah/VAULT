#include "ui/tray.h"
#include "ui/text.h"

#include <QAction>
#include <QCoreApplication>
#include <QDir>
#include <QIcon>
#include <QMenu>
#include <QSettings>
#include <QSystemTrayIcon>

#include "ui/icons.h"
#include "ui/palette.h"

namespace vault::ui {

namespace {

const char* const kRunKey = "HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run";
const char* const kRunName = "VAULT";

QIcon trayIcon() {
    QIcon result;
    for (int size : {16, 20, 24, 32}) {
        result.addPixmap(iconPixmap("shield-check", QColor(palette::kColorPrimary), size));
    }
    return result;
}

}  // namespace

Tray::Tray(QObject* parent) : QObject(parent) {
    icon_ = new QSystemTrayIcon(trayIcon(), this);
    icon_->setToolTip("VAULT");
    menu_ = new QMenu;
    QAction* open = menu_->addAction(icon("app-window", QColor(palette::kTextSecondary), 16), Text::tr("Open VAULT"));
    lock_ = menu_->addAction(icon("lock", QColor(palette::kTextSecondary), 16), Text::tr("Lock now"));
    menu_->addSeparator();
    QAction* quit = menu_->addAction(icon("power", QColor(palette::kTextSecondary), 16), Text::tr("Quit VAULT"));
    lock_->setEnabled(false);
    icon_->setContextMenu(menu_);
    connect(open, &QAction::triggered, this, &Tray::openRequested);
    connect(lock_, &QAction::triggered, this, &Tray::lockRequested);
    connect(quit, &QAction::triggered, this, &Tray::quitRequested);
    connect(icon_, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) {
            emit openRequested();
        }
    });
    connect(icon_, &QSystemTrayIcon::messageClicked, this, &Tray::openRequested);
}

Tray::~Tray() {
    delete menu_;  // a context menu has no parent of its own
}

bool Tray::available() { return QSystemTrayIcon::isSystemTrayAvailable(); }

void Tray::setShown(bool shown) {
    shown_ = shown;
    icon_->setVisible(shown);
}

bool Tray::shown() const { return shown_; }

void Tray::setLockEnabled(bool enabled) { lock_->setEnabled(enabled); }

void Tray::notify(const QString& title, const QString& text) {
    if (!icon_->isVisible()) {
        icon_->show();  // a pop-up needs the icon; it stays until VAULT is next shown
    }
    icon_->showMessage(title, text, QSystemTrayIcon::Information, 6000);
}

bool startsWithWindows() {
    QSettings run(kRunKey, QSettings::NativeFormat);
    return run.contains(kRunName);
}

bool setStartWithWindows(bool on) {
    QSettings run(kRunKey, QSettings::NativeFormat);
    if (on) {
        // Quoted: the path may hold spaces. Always this vault.exe, so a moved VAULT is fixed by
        // switching it off and on.
        const QString exe = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
        run.setValue(kRunName, QString("\"%1\" %2").arg(exe, kAutostartArgument));
    } else {
        run.remove(kRunName);
    }
    run.sync();
    return run.status() == QSettings::NoError && startsWithWindows() == on;
}

void followStartWithWindows() {
    if (!startsWithWindows()) {
        return;
    }
    QSettings run(kRunKey, QSettings::NativeFormat);
    const QString exe = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
    if (!run.value(kRunName).toString().startsWith(QString("\"%1\"").arg(exe), Qt::CaseInsensitive)) {
        setStartWithWindows(true);
    }
}

}  // namespace vault::ui
