#pragma once

#include <QObject>
#include <QString>

class QAction;
class QMenu;
class QSystemTrayIcon;

namespace vault::ui {

// VAULT's icon in the Windows notification area, by the clock (M17): shown while VAULT may be
// hidden there (Settings -> General -> Application). Clicking it opens VAULT; its menu has Open,
// Lock now and Quit. It also shows VAULT's small pop-up notifications.
class Tray : public QObject {
    Q_OBJECT

public:
    explicit Tray(QObject* parent = nullptr);
    ~Tray() override;

    [[nodiscard]] static bool available();  // false if Windows offers no notification area
    void setShown(bool shown);
    [[nodiscard]] bool shown() const;
    void setLockEnabled(bool enabled);  // "Lock now": only while unlocked
    // A pop-up from the tray icon (shows the icon for it if hidden). Never a secret, name or site.
    void notify(const QString& title, const QString& text);

signals:
    void openRequested();
    void lockRequested();
    void quitRequested();

private:
    QSystemTrayIcon* icon_ = nullptr;
    QMenu* menu_ = nullptr;
    QAction* lock_ = nullptr;
    bool shown_ = false;
};

// "Start VAULT with Windows": an entry for this vault.exe in the current user's start-up list
// (HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Run). No admin rights needed;
// read from Windows each time, so removing it in Task Manager shows here too.
[[nodiscard]] bool startsWithWindows();
bool setStartWithWindows(bool on);  // false if Windows refused the change
// If Start with Windows is on but names another vault.exe, points it at this one (I1).
void followStartWithWindows();

// The command-line word the start-up entry adds, so VAULT knows Windows started it.
inline constexpr const char* kAutostartArgument = "--autostart";

}  // namespace vault::ui
