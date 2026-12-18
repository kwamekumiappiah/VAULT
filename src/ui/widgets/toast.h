#pragma once

#include <QFrame>
#include <QTimer>

class QLabel;
class QPropertyAnimation;
class QPushButton;

namespace vault::ui {

class CountdownBar;

// A rounded "pill" that floats near the bottom centre of its parent for short messages,
// the clipboard countdown and offers like "Deleted X. [Undo]". It is not part of any layout,
// so showing it never moves other widgets. Mouse clicks pass straight through it, except
// while it shows an action button.
class Toast : public QFrame {
    Q_OBJECT

public:
    explicit Toast(QWidget* parent);

    void showMessage(const QString& text, int durationMs = 2500);

    // Countdown: start drains the bar over remainingMs (out of totalMs); the text is set separately.
    void startCountdown(int remainingMs, int totalMs);
    void setCountdownText(const QString& text);

    // A message with a button (e.g. "Undo") and a bar that drains over durationMs; then it hides.
    void showAction(const QString& text, const QString& actionText, int durationMs);

    // Floats this many pixels higher than usual (a second toast sits above the first).
    void setLift(int pixels);

signals:
    void actionTriggered();  // the action button was clicked

public slots:
    void dismiss();
    void dismissAction();  // hides it only if it is showing an action

protected:
    // Watches the parent's resize events so the toast stays at the bottom centre.
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void showFloating();
    void reposition();
    void setActionMode(bool on);  // the button shows and the pill takes clicks only with an action
    void setLabelText(const QString& text);
    // Fits the text into the pill: a long name in quotes is shortened ("Saved changes to "Very lo..."")
    // so the rest of the sentence stays whole; any other long text ends in "...".
    void fitText();

    QLabel* label_ = nullptr;
    QPushButton* action_ = nullptr;
    CountdownBar* bar_ = nullptr;
    QPropertyAnimation* barAnimation_ = nullptr;  // drains the bar smoothly during a countdown
    QTimer hideTimer_;
    QString fullText_;  // the message before fitting
    int lift_ = 0;
};

}  // namespace vault::ui
