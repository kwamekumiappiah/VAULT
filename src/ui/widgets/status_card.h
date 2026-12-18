#pragma once

#include <QFrame>

class QLabel;
class QVBoxLayout;
class QTime;

namespace vault::ui {

class CountdownBar;

// The card at the bottom of the sidebar: "Vault Unlocked", when it was unlocked,
// a Lock Vault button (Ctrl+L) and a power button that locks and quits.
class StatusCard : public QFrame {
    Q_OBJECT

public:
    explicit StatusCard(QWidget* parent = nullptr);

    // Remembers when it was unlocked ("Unlocked at 11:24 PM", in Windows' time format): shown
    // while auto-lock is off, and as a tooltip otherwise.
    void setUnlockedAt(const QTime& time);
    // The auto-lock countdown: "Auto-lock in 4:48" with a draining bar (amber in the last
    // seconds). Off: the bar hides and the note says when it was unlocked.
    void setAutoLock(bool enabled, int secondsLeft, double fractionLeft, bool warning);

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
    CountdownBar* bar_ = nullptr;
    QString unlockedText_;
    bool warning_ = false;
    QWidget* details_ = nullptr;  // shield, "Vault Unlocked" and the note
    QVBoxLayout* layout_ = nullptr;
    bool compact_ = false;
};

}  // namespace vault::ui
