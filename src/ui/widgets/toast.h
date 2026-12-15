#pragma once

#include <QFrame>
#include <QTimer>

class QLabel;
class QPropertyAnimation;

namespace vault::ui {

class CountdownBar;

// A rounded "pill" that floats near the bottom centre of its parent for short messages
// and the clipboard countdown. It is not part of any layout, so showing it never moves
// other widgets, and mouse clicks pass straight through it.
class Toast : public QFrame {
    Q_OBJECT

public:
    explicit Toast(QWidget* parent);

    void showMessage(const QString& text, int durationMs = 2500);

    // Countdown: start drains the bar over remainingMs (out of totalMs); the text is set separately.
    void startCountdown(int remainingMs, int totalMs);
    void setCountdownText(const QString& text);

public slots:
    void dismiss();

protected:
    // Watches the parent's resize events so the toast stays at the bottom centre.
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void showFloating();
    void reposition();

    QLabel* label_ = nullptr;
    CountdownBar* bar_ = nullptr;
    QPropertyAnimation* barAnimation_ = nullptr;  // drains the bar smoothly during a countdown
    QTimer hideTimer_;
};

}  // namespace vault::ui
