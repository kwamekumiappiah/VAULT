#pragma once

#include <QFrame>

class QLabel;
class QVBoxLayout;
class QTime;

namespace vault::ui {

// The card at the bottom of the sidebar: "Vault Unlocked", when it was unlocked,
// a Lock Vault button (Ctrl+L) and a power button that locks and quits.
class StatusCard : public QFrame {
    Q_OBJECT

public:
    explicit StatusCard(QWidget* parent = nullptr);

    // Shows "Unlocked at 11:24 PM" (in Windows' time format). Replaced by the
    // auto-lock countdown in M12.
    void setUnlockedAt(const QTime& time);

    // Slim version for short windows: only the Lock Vault and power buttons; the
    // "Unlocked at" note moves into a tooltip.
    void setCompact(bool compact);
    bool isCompact() const { return compact_; }
    int compactSaving() const;  // how many pixels shorter the slim version is

signals:
    void lockRequested();
    void quitRequested();

private:
    QLabel* note_ = nullptr;
    QWidget* details_ = nullptr;  // shield, "Vault Unlocked" and the note
    QVBoxLayout* layout_ = nullptr;
    bool compact_ = false;
};

}  // namespace vault::ui
