#pragma once

#include <QMainWindow>
#include <QTimer>

#include "core/auto_lock.h"
#include "core/entry.h"
#include "core/settings.h"

class QStackedWidget;

namespace vault::ui {

class ClipboardGuard;
class CommandPalette;
class TitleBar;
class Toast;
class SetupScreen;
class UnlockScreen;
class VaultScreen;

// VAULT's frameless main window: our own TitleBar on top, the Unlock/Vault screens below.
// On Windows it keeps a real (invisible) frame so Windows handles moving, resizing,
// snapping and the snap-layouts menu; see nativeEvent().
class AppWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit AppWindow(QWidget* parent = nullptr);
    ~AppWindow() override;

protected:
    void showEvent(QShowEvent* event) override;
    void changeEvent(QEvent* event) override;
    bool nativeEvent(const QByteArray& eventType, void* message, qintptr* result) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private slots:
    void showVault();
    void lock();
    void onCopyRequested(const QString& text, bool sensitive, const QString& what);
    void applySettings(const vault::core::Settings& settings);
    void updateAutoLock();  // every 200 ms while unlocked: the status card, the warning, locking

private:
    void toggleMaximized();
    void updatePalette();  // fills the palette for the top search box's text and places it
    void placeBanner();  // the banner sits behind the vault's "My Vault" strip, up to the window's top

    class AmbientBackground* ambient_ = nullptr;
    TitleBar* titleBar_ = nullptr;
    QWidget* sidebarHost_ = nullptr;  // the vault's sidebar card; shown only while unlocked
    QStackedWidget* stack_ = nullptr;
    SetupScreen* setupScreen_ = nullptr;  // TEMPORARY: shown first on every launch until M16
    bool vaultCreated_ = false;           // TEMPORARY: Setup was completed in this run (M16: a vault file exists)
    UnlockScreen* unlockScreen_ = nullptr;
    VaultScreen* vaultScreen_ = nullptr;
    ClipboardGuard* clipboard_ = nullptr;
    Toast* toast_ = nullptr;
    CommandPalette* palette_ = nullptr;  // Ctrl+K: floats under the top search box
    bool nativeFrameReady_ = false;
    bool sessionWatched_ = false;  // Windows tells us when it locks (WTSRegisterSessionNotification)

    // Settings (M12), in memory until storage (M14), and the idle auto-lock they drive.
    core::Settings settings_;
    core::AutoLock autoLock_;
    QTimer autoLockTick_;
    Toast* lockWarning_ = nullptr;  // "VAULT locks in 0:12", above any other message
    bool warningShown_ = false;
    bool unlocked() const;
    void lockBecause(const QString& reason);  // locks, then says why on the Unlock screen

    // TEMPORARY: the synthetic demo vault, kept in memory while VAULT runs so category
    // changes survive lock/unlock. Lost on quit until real storage (M14); wiped on lock from M16.
    core::VaultData vault_;
};

}  // namespace vault::ui
