#pragma once

#include <QObject>

class QLocalServer;

namespace vault::ui {

// One VAULT at a time for this Windows account (I1). Two copies could both write to the
// vault; and the installer, before replacing the program, checks the "VAULT is running" mark
// this holds (a Windows named mutex, kRunningMutex) and asks you to close VAULT first.
// A second start finds the first one, asks it to come forward, and quits.
class SingleInstance : public QObject {
    Q_OBJECT

public:
    explicit SingleInstance(QObject* parent = nullptr);
    ~SingleInstance() override;

    // True if this is the only VAULT: it holds the mark and listens for later starts. False if
    // another one runs: it was asked to come forward, and this one should quit.
    // `waitMs`: after Restart now (L3), the VAULT that started this one is still closing: wait up
    // to this long for it to go before giving up.
    [[nodiscard]] bool claim(int waitMs = 0);

signals:
    void activateRequested();  // VAULT was started again: show the window

private:
    QLocalServer* server_ = nullptr;
    void* mutex_ = nullptr;  // the Windows handle (HANDLE)
};

// The name the installer looks for (packaging/vault.iss, AppMutex). Keep the two the same.
inline constexpr const char* kRunningMutex = "VAULT.PasswordManager.Running";

}  // namespace vault::ui
