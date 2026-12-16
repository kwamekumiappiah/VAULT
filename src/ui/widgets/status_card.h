#pragma once

#include <QFrame>

namespace vault::ui {

// The card at the bottom of the sidebar: "Vault Unlocked", the auto-lock line,
// a Lock Vault button (Ctrl+L) and a power button that locks and quits.
class StatusCard : public QFrame {
    Q_OBJECT

public:
    explicit StatusCard(QWidget* parent = nullptr);

signals:
    void lockRequested();
    void quitRequested();
};

}  // namespace vault::ui
