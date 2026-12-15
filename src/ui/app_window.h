#pragma once

#include <QMainWindow>

class QStackedWidget;

namespace vault::ui {

class ClipboardGuard;
class Toast;
class UnlockScreen;
class VaultScreen;

class AppWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit AppWindow(QWidget* parent = nullptr);

private slots:
    void showVault();
    void lock();
    void onCopyRequested(const QString& text, bool sensitive, const QString& what);

private:
    QStackedWidget* stack_ = nullptr;
    UnlockScreen* unlockScreen_ = nullptr;
    VaultScreen* vaultScreen_ = nullptr;
    ClipboardGuard* clipboard_ = nullptr;
    Toast* toast_ = nullptr;
};

}  // namespace vault::ui
