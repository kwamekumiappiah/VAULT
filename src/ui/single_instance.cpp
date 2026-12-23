#include "ui/single_instance.h"

#include <QLocalServer>
#include <QLocalSocket>
#include <QString>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace vault::ui {

namespace {

// Per Windows account, so two people signed in on one PC each have their own VAULT.
QString serverName() {
    QString user = qEnvironmentVariable("USERNAME");
    if (user.isEmpty()) {
        user = QStringLiteral("user");
    }
    return QStringLiteral("VAULT.PasswordManager.%1").arg(user);
}

}  // namespace

SingleInstance::SingleInstance(QObject* parent) : QObject(parent) {}

SingleInstance::~SingleInstance() {
#ifdef Q_OS_WIN
    if (mutex_ != nullptr) {
        CloseHandle(static_cast<HANDLE>(mutex_));
    }
#endif
}

bool SingleInstance::claim() {
    bool first = true;
#ifdef Q_OS_WIN
    HANDLE mutex = CreateMutexW(nullptr, FALSE, reinterpret_cast<LPCWSTR>(QString(kRunningMutex).utf16()));
    first = mutex == nullptr || GetLastError() != ERROR_ALREADY_EXISTS;
    if (first) {
        mutex_ = mutex;
    } else if (mutex != nullptr) {
        CloseHandle(mutex);
    }
#endif
    if (!first) {
        // Ask the running VAULT to come forward. Windows lets a program bring its window to the
        // front only if the one in front allows it: this one is, so it allows that.
#ifdef Q_OS_WIN
        AllowSetForegroundWindow(ASFW_ANY);
#endif
        QLocalSocket socket;
        socket.connectToServer(serverName());
        if (socket.waitForConnected(1000)) {
            socket.write("show");
            socket.waitForBytesWritten(1000);
            socket.disconnectFromServer();
        }
        return false;
    }
    server_ = new QLocalServer(this);
    server_->setSocketOptions(QLocalServer::UserAccessOption);  // only this Windows account
    if (server_->listen(serverName())) {
        connect(server_, &QLocalServer::newConnection, this, [this] {
            while (QLocalSocket* socket = server_->nextPendingConnection()) {
                connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
                emit activateRequested();
            }
        });
    }
    return true;
}

}  // namespace vault::ui
