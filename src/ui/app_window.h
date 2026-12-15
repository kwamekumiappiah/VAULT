#pragma once

#include <QMainWindow>

class QStackedWidget;

namespace vault::ui {

class UnlockScreen;
class VaultScreen;

class AppWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit AppWindow(QWidget* parent = nullptr);

private slots:
    void showVault();
    void lock();

private:
    QStackedWidget* stack_ = nullptr;
    UnlockScreen* unlockScreen_ = nullptr;
    VaultScreen* vaultScreen_ = nullptr;
};

}  // namespace vault::ui
