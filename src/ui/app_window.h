#pragma once

#include <QMainWindow>
#include <QPointer>
#include <QTimer>

#include "core/auto_lock.h"
#include "core/entry.h"
#include "core/password_generator.h"
#include "core/settings.h"
#include "core/vault_session.h"

#include <atomic>
#include <filesystem>
#include <optional>
#include <thread>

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
    // Uses them (not saved: see saveSettings). `fromPage`: they came from the Settings page, which
    // already shows them; otherwise the page is given them too (unlock, a backup, a restore).
    void applySettings(const vault::core::Settings& settings, bool fromPage = false);
    void saveSettings(const vault::core::Settings& settings);   // the Settings page changed them
    void updateAutoLock();  // every 200 ms while unlocked: the status card, the warning, locking

private:
    void toggleMaximized();
    void updatePalette();  // fills the palette for the top search box's text and places it
    void placeBanner();  // the banner sits behind the vault's "My Vault" strip, up to the window's top

    class AmbientBackground* ambient_ = nullptr;
    TitleBar* titleBar_ = nullptr;
    QWidget* sidebarHost_ = nullptr;  // the vault's sidebar card; shown only while unlocked
    QStackedWidget* stack_ = nullptr;
    SetupScreen* setupScreen_ = nullptr;  // when there's no vault file yet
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

    // M16: the vault file. The session holds the key and the decrypted details while unlocked;
    // vault_ is the screens' working copy of those details (never a password), wiped on lock.
    std::filesystem::path vaultPath_;
    core::VaultSession session_;
    core::VaultData vault_;
    // Argon2id takes a moment, so it runs on a worker thread while the screen says so. The
    // session is touched by one thread at a time: never by the UI while `working_`.
    std::thread worker_;
    bool working_ = false;
    // What the toast's Undo button undoes: a delete (the vault screen's), a restore (switch back)
    // or an import (B2).
    enum class ToastUndo { Delete, Restore, Import };
    ToastUndo toastUndo_ = ToastUndo::Delete;
    core::VaultSession::ImportResult lastImport_;  // what Undo after an import takes away
    // The master password's strength level (only the level), scored as it is typed in; handed to
    // the Vault Health card once the vault opens.
    std::optional<core::Strength> pendingMasterStrength_;
    int failedAttempts_ = 0;  // wrong master passwords in a row (a growing wait after each)

    void showStartScreen();   // Setup if there's no vault file, Unlock otherwise
    void startUnlock();
    void startCreate();
    void finishOpen(core::session::Status status, bool created);
    void wipeWorkingCopy();
    void changeMasterPassword();
    // R6: Unlock → "Forgot master password?"; Settings / Security Center → set up, replace, remove.
    void recoverMasterPassword();
    void setUpRecoveryKey();
    void removeRecoveryKey();
    void backupVault();    // B1: Settings → Backup Vault
    void restoreBackup();  // B1: Settings → Restore Backup, or from the Unlock / Setup screen
    void manageBackups();  // B1: Settings → Manage Backups
    void exportVault();  // B2: Settings → Export Vault
    void importData();   // B2: Settings → Import Data
    void undoImport();   // B2: Undo in the toast after an import
    void switchBack();     // B1: the safety copy back in place (Undo after a restore)
    // Restores chosen (already checked to look like a VAULT file); switchingBack: it is the
    // safety copy, and the dialog says so.
    void restoreFrom(const QString& chosen, bool switchingBack);
    QPointer<QDialog> openDialog_;  // the change-password dialog while open (closed on lock)
    void joinWorker();
};

}  // namespace vault::ui
