#pragma once

#include <QObject>
#include <QString>
#include <QTimer>
#include <chrono>

#include "core/clipboard_countdown.h"

namespace vault::ui {

// Puts text on the clipboard. For sensitive text (passwords) it asks Windows to keep it out of
// clipboard history and cloud sync, and wipes the clipboard when the countdown ends, but only
// if the clipboard still holds VAULT's copy. It never stores the copied text itself.
// The decisions are made by core::ClipboardCountdown; this class only talks to Qt.
class ClipboardGuard : public QObject {
    Q_OBJECT

public:
    explicit ClipboardGuard(QObject* parent = nullptr);

    void copy(const QString& text, bool sensitive);
    void setClearAfter(int seconds);  // from Settings; applies from the next copy

public slots:
    // Wipes the clipboard now if a sensitive copy is still pending (used on lock and on quit).
    void clearNow();

signals:
    void countdownStarted(int remainingMs, int totalMs);  // for the bar
    void countdownTick(int secondsLeft);                  // for the text, when the number changes
    void cleared();                                       // VAULT wiped its sensitive copy
    void cancelled();                                     // nothing of VAULT's left to wipe

private slots:
    void onTick();
    void onClipboardChanged();

private:
    void apply(core::ClipboardCountdown::Action action);

    core::ClipboardCountdown countdown_{std::chrono::seconds(20)};  // Settings change it (setClearAfter)
    QTimer tick_;
    int lastSecondsShown_ = -1;
};

}  // namespace vault::ui
