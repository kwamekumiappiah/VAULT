#include "ui/services/clipboard_guard.h"

#include <QByteArray>
#include <QClipboard>
#include <QGuiApplication>
#include <QMimeData>

namespace vault::ui {

namespace {

using Clock = core::ClipboardCountdown::Clock;
using Action = core::ClipboardCountdown::Action;

constexpr int kTickMs = 100;  // check the deadline 10 times a second

// Asks Windows not to record this clipboard content in clipboard history (Win+V),
// not to sync it to the cloud clipboard, and not to pass it to clipboard monitors.
void markAsSensitive(QMimeData& mime) {
#ifdef Q_OS_WIN
    const QByteArray dwordZero(4, '\0');  // a 32-bit zero means "no"
    mime.setData(R"(application/x-qt-windows-mime;value="ExcludeClipboardContentFromMonitorProcessing")", dwordZero);
    mime.setData(R"(application/x-qt-windows-mime;value="CanIncludeInClipboardHistory")", dwordZero);
    mime.setData(R"(application/x-qt-windows-mime;value="CanUploadToCloudClipboard")", dwordZero);
#else
    (void)mime;
#endif
}

bool clipboardIsOurs() {
    return QGuiApplication::clipboard()->ownsClipboard();
}

}  // namespace

ClipboardGuard::ClipboardGuard(QObject* parent) : QObject(parent) {
    tick_.setInterval(kTickMs);
    connect(&tick_, &QTimer::timeout, this, &ClipboardGuard::onTick);
    connect(QGuiApplication::clipboard(), &QClipboard::dataChanged,
            this, &ClipboardGuard::onClipboardChanged);
}

void ClipboardGuard::setClearAfter(int seconds) {
    countdown_.set_delay(std::chrono::seconds(seconds));
}

void ClipboardGuard::copy(const QString& text, bool sensitive) {
    auto* mime = new QMimeData;
    mime->setText(text);
    if (sensitive) {
        markAsSensitive(*mime);
    }
    QGuiApplication::clipboard()->setMimeData(mime);  // the clipboard takes ownership of mime

    const auto now = Clock::now();
    const Action action = countdown_.on_copy(sensitive, now);

    if (countdown_.pending()) {
        tick_.start();
        lastSecondsShown_ = countdown_.seconds_left(now);
        emit countdownStarted(static_cast<int>(countdown_.remaining(now).count()),
                              static_cast<int>(countdown_.delay().count()));
        emit countdownTick(lastSecondsShown_);
    }
    apply(action);
}

void ClipboardGuard::clearNow() {
    apply(countdown_.on_lock_or_quit(clipboardIsOurs()));
}

void ClipboardGuard::onTick() {
    const auto now = Clock::now();
    const Action action = countdown_.on_tick(now, clipboardIsOurs());
    if (action != Action::None) {
        apply(action);
        return;
    }
    const int seconds = countdown_.seconds_left(now);
    if (seconds != lastSecondsShown_) {
        lastSecondsShown_ = seconds;
        emit countdownTick(seconds);
    }
}

void ClipboardGuard::onClipboardChanged() {
    // Fires for every clipboard change, ours included; the countdown ignores our own.
    apply(countdown_.on_clipboard_changed(clipboardIsOurs()));
}

void ClipboardGuard::apply(Action action) {
    switch (action) {
    case Action::None:
        return;
    case Action::Wipe:
        tick_.stop();
        QGuiApplication::clipboard()->clear();
        emit cleared();
        return;
    case Action::Cancel:
        tick_.stop();
        emit cancelled();
        return;
    }
}

}  // namespace vault::ui
