#include "ui/app_window.h"
#include "ui/text.h"

#include <algorithm>
#include <iterator>
#include <QApplication>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QScreen>
#include <QShortcut>
#include <QLineEdit>
#include <QKeyEvent>
#include <QStackedWidget>
#include <QToolTip>
#include <QVBoxLayout>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QCloseEvent>
#include <QDateTime>
#include <QFileDialog>
#include <QGuiApplication>
#include <QSaveFile>
#include <QStyleHints>
#include <QFileInfo>
#include <QLocale>
#include <QTimer>
#include <QStandardPaths>
#include <algorithm>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX  // stop windows.h defining min/max macros, which break std::min
#endif
#include <windows.h>
#include <windowsx.h>  // GET_X_LPARAM / GET_Y_LPARAM
#include <wtsapi32.h>  // WTSRegisterSessionNotification: hear when Windows locks
#endif

#include "core/crypto.h"
#include "core/entry_list.h"
#include "core/password_generator.h"
#include "core/storage.h"
#include "ui/dialogs/backups_dialog.h"
#include "ui/dialogs/change_master_dialog.h"
#include "ui/dialogs/confirm_dialog.h"
#include "ui/dialogs/export_dialog.h"
#include "ui/dialogs/import_dialog.h"
#include "ui/dialogs/recovery_key_dialog.h"
#include "ui/dialogs/restore_backup_dialog.h"
#include "ui/services/site_icon_service.h"
#include "ui/native_window.h"
#include "ui/screens/setup_screen.h"
#include "ui/screens/unlock_screen.h"
#include "ui/generator_support.h"
#include "ui/glass.h"
#include "ui/motion.h"
#include "ui/palette.h"
#include "ui/theme.h"
#include "ui/tray.h"
#include "ui/layout_metrics.h"
#include "ui/screens/settings_page.h"
#include "ui/screens/vault_screen.h"
#include "ui/services/clipboard_guard.h"
#include "ui/widgets/ambient_background.h"
#include "ui/widgets/sidebar.h"
#include "ui/widgets/title_bar.h"
#include "ui/widgets/toast.h"
#include "ui/widgets/command_palette.h"

namespace vault::ui {

namespace {
constexpr int kDesignWidth = 1600;   // default size, from docs/design/reference/vault-main.png
constexpr int kDesignHeight = 940;
constexpr int kMinWidth = 1100;
constexpr int kMinHeight = 700;

// %LOCALAPPDATA%\VAULT\vault.db: this PC's own app data, which OneDrive doesn't sync.
std::filesystem::path defaultVaultPath() {
    QString base = qEnvironmentVariable("LOCALAPPDATA");
    if (base.isEmpty()) {
        base = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    }
    return std::filesystem::path(QDir(base).filePath(QStringLiteral("VAULT/vault.db")).toStdWString());
}

// A new vault starts with these categories and no credentials.
std::vector<core::Category> startingCategories() {
    // Named in the chosen language (L3); they are the person's own categories from then on.
    return {{1, Text::tr("Personal").toStdString(), "user"},
            {2, Text::tr("Work").toStdString(), "briefcase"},
            {3, Text::tr("Finance").toStdString(), "wallet"}};
}

// After the nth wrong master password in a row: 1, 2, 4, 8, 16, then 30 s.
int waitAfterWrong(int failures) {
    return failures <= 0 ? 0 : std::min(30, 1 << std::min(failures - 1, 5));
}
}  // namespace

AppWindow::AppWindow(QWidget* parent)
    : QMainWindow(parent),
      autoLock_(std::chrono::minutes(settings_.auto_lock_minutes), std::chrono::seconds(settings_.lock_warning_seconds),
                core::AutoLock::Clock::now()) {
    setObjectName("appWindow");
    setWindowFlags(windowFlags() | Qt::FramelessWindowHint);  // no Windows title bar; we draw our own
    // First, before any screen builds its menus: tooltips and menus get rounded corners, which
    // must be set up before Qt first prepares a menu (see native_window.cpp).
    roundAllPopups(this);
    // Website icons (W2): made before the screens, which find it through instance(). Off until
    // the vault's settings say otherwise.
    new SiteIconService(this);

    // The window's background: deep navy with soft blue light, the banner and the panels'
    // glow. The glass panels are see-through, so this shows through them.
    ambient_ = new AmbientBackground(this);
    QWidget* root = ambient_;
    root->setObjectName("appRoot");

    titleBar_ = new TitleBar(this, root);
    stack_ = new QStackedWidget(root);
    setupScreen_ = new SetupScreen(stack_);
    unlockScreen_ = new UnlockScreen(stack_);
    vaultScreen_ = new VaultScreen(stack_);
    stack_->addWidget(setupScreen_);
    stack_->addWidget(unlockScreen_);
    stack_->addWidget(vaultScreen_);

    // The vault's sidebar is a floating card on the left, from level with the search box down
    // to level with the panels' bottom; the top bar and the screens sit to its right.
    sidebarHost_ = new QWidget(root);
    auto* sidebarLayout = new QVBoxLayout(sidebarHost_);
    sidebarLayout->setContentsMargins(layout::kEdge, TitleBar::contentTop(), 0, layout::kEdge);
    sidebarLayout->addWidget(vaultScreen_->sidebar());
    sidebarHost_->hide();  // only while the vault is unlocked

    auto* right = new QVBoxLayout;
    right->setContentsMargins(0, 0, 0, 0);
    right->setSpacing(0);
    right->addWidget(titleBar_);
    right->addWidget(stack_, 1);

    auto* layout = new QHBoxLayout(root);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(sidebarHost_);
    layout->addLayout(right, 1);
    setCentralWidget(root);

    // The glass panels glow softly into the background, and the banner follows the vault's
    // layout as the window changes size.
    for (QWidget* panel : vaultScreen_->glassPanels()) {
        ambient_->addGlowPanel(panel);
    }
    ambient_->addGlowPanel(vaultScreen_->sidebar());
    connect(vaultScreen_, &VaultScreen::bannerAreaChanged, this, &AppWindow::placeBanner);

    // The toast floats on top of the content (not in the layout). The lock warning is a second
    // one, so it never replaces a clipboard countdown or an Undo offer (it sits above them).
    toast_ = new Toast(root);
    lockWarning_ = new Toast(root);
    palette_ = new CommandPalette(root);

    setWindowTitle("VAULT");
    setMinimumSize(kMinWidth, kMinHeight);
    if (const QScreen* screen = this->screen()) {
        // The design's size, shrunk to fit this screen, and centred.
        const QRect available = screen->availableGeometry();
        const int width = std::min(kDesignWidth, available.width() * 92 / 100);
        const int height = std::min(kDesignHeight, available.height() * 92 / 100);
        resize(width, height);
        move(available.center() - QPoint(this->width() / 2, this->height() / 2));
    } else {
        resize(kDesignWidth, kDesignHeight);
    }

    clipboard_ = new ClipboardGuard(this);

    vaultPath_ = defaultVaultPath();
    connect(unlockScreen_, &UnlockScreen::unlockRequested, this, &AppWindow::startUnlock);
    connect(unlockScreen_, &UnlockScreen::forgotPasswordRequested, this, &AppWindow::recoverMasterPassword);
    connect(setupScreen_, &SetupScreen::createRequested, this, &AppWindow::startCreate);
    connect(vaultScreen_, &VaultScreen::lockRequested, this, &AppWindow::lock);
    connect(vaultScreen_, &VaultScreen::quitRequested, this, [this] {
        lock();   // wipe the clipboard and clear the screens first
        quitApp();
    });
    connect(vaultScreen_, &VaultScreen::copyRequested, this, &AppWindow::onCopyRequested);
    connect(vaultScreen_, &VaultScreen::notify, this, [this](const QString& message) { toast_->showMessage(message); });
    connect(vaultScreen_, &VaultScreen::undoOffered, this,
            [this](const QString& message, int durationMs) {
                toastUndo_ = ToastUndo::Delete;
                toast_->showAction(message, Text::tr("Undo"), durationMs);
            });
    connect(vaultScreen_, &VaultScreen::undoClosed, this, [this] {
        if (toastUndo_ == ToastUndo::Delete) {
            toast_->dismissAction();  // only a delete's Undo; a restore's stays
        }
    });
    // The toast's Undo: a delete's (the vault screen), or a restore's (switch back).
    connect(toast_, &Toast::actionTriggered, this, [this] {
        const ToastUndo undo = toastUndo_;
        toastUndo_ = ToastUndo::Delete;
        if (undo == ToastUndo::Restart) {
            restartApp();
        } else if (undo == ToastUndo::Restore) {
            switchBack();
        } else if (undo == ToastUndo::Import) {
            undoImport();
        } else {
            vaultScreen_->undoDelete();
        }
    });
    // The top search box opens the command palette (it no longer filters the list as you type;
    // the palette's "Show all results" does that).
    connect(titleBar_, &TitleBar::searchTextChanged, this, [this] { updatePalette(); });
    titleBar_->searchBox()->installEventFilter(this);
    connect(palette_, &CommandPalette::closeRequested, this, [this] {
        titleBar_->clearSearch();
        vaultScreen_->focusList();
    });
    connect(titleBar_, &TitleBar::maximizeClicked, this, &AppWindow::toggleMaximized);

    auto* lockShortcut = new QShortcut(QKeySequence("Ctrl+L"), this);
    connect(lockShortcut, &QShortcut::activated, this, [this] {
        if (stack_->currentWidget() == vaultScreen_) {  // only when unlocked
            lock();
        }
    });

    auto* searchShortcut = new QShortcut(QKeySequence("Ctrl+K"), this);
    connect(searchShortcut, &QShortcut::activated, titleBar_, &TitleBar::focusSearch);

    connect(clipboard_, &ClipboardGuard::countdownStarted, toast_, &Toast::startCountdown);
    connect(clipboard_, &ClipboardGuard::countdownTick, this, [this](int secondsLeft) {
        // Shown like a clock: "0:20", "0:19", ... ("%2" is padded to two digits with '0').
        toast_->setCountdownText(Text::tr("Password copied · Auto-clear %1:%2")
                                     .arg(secondsLeft / 60)
                                     .arg(secondsLeft % 60, 2, 10, QLatin1Char('0')));
    });
    connect(clipboard_, &ClipboardGuard::cleared, this, [this] { toast_->showMessage(Text::tr("Clipboard cleared.")); });
    connect(clipboard_, &ClipboardGuard::cancelled, toast_, &Toast::dismiss);
    connect(qApp, &QCoreApplication::aboutToQuit, clipboard_, &ClipboardGuard::clearNow);

    // Switching to another app or minimizing VAULT hides a revealed password at once.
    connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
        if (state != Qt::ApplicationActive) {
            vaultScreen_->hideRevealedPassword();
        }
    });

    // Settings (M12): the page reports changes; auto-lock runs while the vault is unlocked.
    connect(vaultScreen_->settingsPage(), &SettingsPage::settingsChanged, this, &AppWindow::saveSettings);
    connect(vaultScreen_->settingsPage(), &SettingsPage::changeMasterPasswordRequested, this,
            &AppWindow::changeMasterPassword);
    connect(vaultScreen_, &VaultScreen::changeMasterPasswordRequested, this, &AppWindow::changeMasterPassword);
    connect(vaultScreen_, &VaultScreen::recoveryKeyRequested, this, &AppWindow::setUpRecoveryKey);
    connect(vaultScreen_->settingsPage(), &SettingsPage::recoveryKeyRequested, this, &AppWindow::setUpRecoveryKey);
    connect(vaultScreen_->settingsPage(), &SettingsPage::removeRecoveryKeyRequested, this,
            &AppWindow::removeRecoveryKey);
    connect(vaultScreen_->settingsPage(), &SettingsPage::backupRequested, this, &AppWindow::backupVault);
    connect(vaultScreen_->settingsPage(), &SettingsPage::restoreRequested, this, &AppWindow::restoreBackup);
    connect(vaultScreen_->settingsPage(), &SettingsPage::manageBackupsRequested, this, &AppWindow::manageBackups);
    connect(vaultScreen_->settingsPage(), &SettingsPage::exportRequested, this, &AppWindow::exportVault);
    connect(vaultScreen_->settingsPage(), &SettingsPage::importRequested, this, &AppWindow::importData);
    connect(unlockScreen_, &UnlockScreen::restoreRequested, this, &AppWindow::restoreBackup);
    connect(setupScreen_, &SetupScreen::restoreRequested, this, &AppWindow::restoreBackup);
    connect(setupScreen_, &SetupScreen::languageChosen, this, &AppWindow::chooseLanguageLocked);
    connect(unlockScreen_, &UnlockScreen::languageChosen, this, &AppWindow::chooseLanguageLocked);
    connect(lockWarning_, &Toast::actionTriggered, this, [this] {
        autoLock_.restart(core::AutoLock::Clock::now());  // "Stay unlocked": starts over in either mode
        updateAutoLock();
    });
    autoLockTick_.setInterval(200);
    connect(&autoLockTick_, &QTimer::timeout, this, &AppWindow::updateAutoLock);
    qApp->installEventFilter(this);  // mouse and keyboard use anywhere in VAULT counts as activity
    applySettings(settings_);

    // M17: the theme and animations, from the small file next to the vault (they apply on the
    // Unlock screen too). Follow Windows switches the moment Windows does.
    connect(vaultScreen_->settingsPage(), &SettingsPage::appearanceChanged, this, &AppWindow::changeAppearance);
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, [this] { applyAppearance(); });

    // M17: the tray icon, and Windows start-up. VAULT quits when it's closed (closeEvent), not
    // when its last window goes: hidden in the tray, it keeps running.
    qApp->setQuitOnLastWindowClosed(false);
    tray_ = new Tray(this);
    connect(tray_, &Tray::openRequested, this, &AppWindow::showFromTray);
    connect(tray_, &Tray::lockRequested, this, [this] {
        if (unlocked()) {
            lockBecause(Text::tr("VAULT locked from the tray."));
        }
    });
    connect(tray_, &Tray::quitRequested, this, [this] {
        if (unlocked()) {
            lock();  // wipe the clipboard and clear the screens first
        }
        quitApp();
    });
    vaultScreen_->settingsPage()->setStartWithWindows(startsWithWindows());
    connect(vaultScreen_->settingsPage(), &SettingsPage::startWithWindowsChanged, this, [this](bool on) {
        if (!setStartWithWindows(on)) {
            toast_->showMessage(Text::tr("Windows didn't accept the change to its start-up list."), 5000);
        }
        vaultScreen_->settingsPage()->setStartWithWindows(startsWithWindows());  // what Windows really has
    });
    loadAppearance();

    lock();  // the app always starts locked
}

AppWindow::~AppWindow() {
    joinWorker();
    if (unlocked()) {
        lock();  // a pending delete is done, then the key and everything decrypted are wiped
    }
    session_.lock();
    qApp->removeEventFilter(this);
#ifdef Q_OS_WIN
    if (sessionWatched_) {
        WTSUnRegisterSessionNotification(reinterpret_cast<HWND>(winId()));
    }
#endif
}

bool AppWindow::unlocked() const {
    return stack_->currentWidget() == vaultScreen_;
}

void AppWindow::saveSettings(const core::Settings& settings) {
    applySettings(settings, true);
    if (session_.is_unlocked() && !working_) {
        const core::session::Status status = session_.save_settings(settings_);
        if (!status.ok()) {
            toast_->showMessage(QString(Text::tr("Couldn't save your settings: %1")).arg(errorText(status)),
                                6000);
        }
    }
}

void AppWindow::applySettings(const core::Settings& settings, bool fromPage) {
    settings_ = core::sanitized(settings);
    if (!fromPage) {
        // The page shows (and saves back) the vault's real settings, last backup time included:
        // without this it kept its defaults, and changing one setting there saved those.
        vaultScreen_->settingsPage()->setSettings(settings_);
    }
    // Show tooltips: with them off, the "point here to read more" cursor goes too (widgets made
    // later read the application's flag; see setHelpCursor in security_cards.cpp).
    if (qApp->property("vaultTooltipsOff").toBool() == settings_.show_tooltips) {
        qApp->setProperty("vaultTooltipsOff", !settings_.show_tooltips);
        for (QWidget* widget : QApplication::allWidgets()) {
            if (widget->property("helpCursor").toBool()) {
                if (settings_.show_tooltips) {
                    widget->setCursor(Qt::WhatsThisCursor);
                } else {
                    widget->unsetCursor();
                }
            }
        }
    }
    clipboard_->setClearAfter(settings_.clipboard_seconds);
    vaultScreen_->applySettings(settings_);
    // A changed time starts again from the full new time.
    autoLock_.set_count_from_unlock(settings_.lock_from_unlock);
    autoLock_.set_times(std::chrono::minutes(settings_.auto_lock_minutes),
                        std::chrono::seconds(settings_.lock_warning_seconds), core::AutoLock::Clock::now());
    if (unlocked()) {
        updateAutoLock();
    }
}

void AppWindow::updateAutoLock() {
    if (!unlocked()) {
        return;
    }
    const auto now = core::AutoLock::Clock::now();
    const core::AutoLock::State state = autoLock_.state(now);
    const int left = autoLock_.seconds_left(now);
    vaultScreen_->sidebar()->setAutoLock(state != core::AutoLock::State::Off, left, autoLock_.fraction_left(now),
                                         state == core::AutoLock::State::Warning);
    if (state == core::AutoLock::State::Lock) {
        lockBecause(QString(Text::tr("VAULT locked after %1 without use."))
                        .arg(minutesCount(settings_.auto_lock_minutes)));
        return;
    }
    // Short, so the time always fits beside the bar and the button (any mouse or key use also stays).
    const QString text = QString(Text::tr("Locking in %1:%2"))
                             .arg(left / 60)
                             .arg(left % 60, 2, 10, QLatin1Char('0'));
    if (state == core::AutoLock::State::Warning) {
        if (!warningShown_) {
            warningShown_ = true;
            lockWarning_->setLift(toast_->isVisible() ? toast_->height() + 10 : 0);
            lockWarning_->showAction(text, Text::tr("Stay unlocked"), static_cast<int>(autoLock_.remaining(now).count()));
            lockWarning_->raise();
        } else {
            lockWarning_->setCountdownText(text);
        }
    } else if (warningShown_) {
        warningShown_ = false;
        lockWarning_->dismiss();
    }
}

void AppWindow::lockBecause(const QString& reason) {
    lock();
    toast_->showMessage(reason, 6000);
    if (!isVisible() && appearance_.notifications) {
        tray_->notify(Text::tr("VAULT locked"), reason);  // hidden in the tray: the toast can't be seen
    }
}

// --- Opening the vault file (M16) ---

void AppWindow::joinWorker() {
    if (worker_.joinable()) {
        worker_.join();
    }
}

void AppWindow::showStartScreen() {
    if (core::VaultSession::exists(vaultPath_)) {
        // Read before the session opens the file again (it isn't open while locked).
        unlockScreen_->setRecoveryAvailable(!session_.is_unlocked() && !working_ &&
                                            core::VaultSession::recovery_key_exists(vaultPath_));
        unlockScreen_->reset();
        stack_->setCurrentWidget(unlockScreen_);
    } else {
        setupScreen_->reset();
        stack_->setCurrentWidget(setupScreen_);
    }
}

void AppWindow::startUnlock() {
    if (working_) {
        return;
    }
    joinWorker();
    std::string password = unlockScreen_->takePassword();  // the box is empty again now
    if (password.empty()) {
        return;
    }
    pendingMasterStrength_ = passwordScorer().score(password).strength;  // only the level is kept
    unlockScreen_->setBusy(true);
    working_ = true;
    worker_ = std::thread([this, password = std::move(password)]() mutable {
        core::session::Status status = session_.unlock(vaultPath_, password);
        core::wipe_secret(password);
        QMetaObject::invokeMethod(this, [this, status] { finishOpen(status, false); }, Qt::QueuedConnection);
    });
}

void AppWindow::startCreate() {
    if (working_) {
        return;
    }
    joinWorker();
    std::string password = setupScreen_->takePassword();  // both boxes are empty again now
    if (password.empty()) {
        return;
    }
    pendingMasterStrength_ = passwordScorer().score(password).strength;  // only the level is kept
    setupScreen_->setBusy(true);
    working_ = true;
    worker_ = std::thread([this, password = std::move(password)]() mutable {
        core::session::Status status = session_.create(vaultPath_, password, core::crypto::default_kdf_cost(),
                                                        core::Settings{}, startingCategories());
        core::wipe_secret(password);
        QMetaObject::invokeMethod(this, [this, status] { finishOpen(status, true); }, Qt::QueuedConnection);
    });
}

void AppWindow::finishOpen(core::session::Status status, bool created) {
    joinWorker();
    working_ = false;
    using core::session::ErrorCode;
    if (status.ok()) {
        failedAttempts_ = 0;
        applySettings(session_.settings());
        vaultScreen_->setMasterStrength(pendingMasterStrength_);
        pendingMasterStrength_.reset();
        showVault();
        if (created) {
            toast_->showMessage(Text::tr("Your vault is ready. Everything you add is encrypted on this PC."), 6000);
        }
        return;
    }
    const QString path = QDir::toNativeSeparators(QString::fromStdWString(vaultPath_.wstring()));
    QString problem;
    pendingMasterStrength_.reset();
    switch (status.code()) {
    case ErrorCode::WrongPasswordOrDamaged:
        ++failedAttempts_;
        unlockScreen_->showWrongPassword(waitAfterWrong(failedAttempts_));
        return;
    case ErrorCode::FileMissing:
        showStartScreen();  // the file is gone: start a new vault
        return;
    case ErrorCode::InUse:
        problem = Text::tr("VAULT is already open in another window. Use that one, or close it first.");
        break;
    case ErrorCode::Damaged:
        problem = QString(Text::tr("The vault file looks damaged, so VAULT can't open it. It was left exactly as it "
                          "is:\n%1")).arg(path);
        break;
    case ErrorCode::NewerVersion:
        problem = Text::tr("This vault was made by a newer version of VAULT. Update VAULT to open it.");
        break;
    case ErrorCode::AlreadyExists:
        problem = QString(Text::tr("There is already a vault at %1.")).arg(path);
        break;
    case ErrorCode::OutOfMemory:
        problem = Text::tr("There isn't enough memory to open the vault. Close some programs and try again.");
        break;
    default:
        problem = QString(Text::tr("VAULT couldn't open the vault file (%1).")).arg(errorText(status));
        break;
    }
    if (created) {
        setupScreen_->showProblem(problem);
        if (status.code() == ErrorCode::AlreadyExists) {
            showStartScreen();
            unlockScreen_->showProblem(Text::tr("A vault already exists here: unlock it with its master password."));
        }
    } else {
        unlockScreen_->showProblem(problem);
    }
}

void AppWindow::changeMasterPassword() {
    if (!session_.is_unlocked() || working_) {
        return;
    }
    ChangeMasterDialog dialog(
        [this](const std::string& current, const std::string& next) {
            if (!session_.is_unlocked()) {
                return core::session::Status(core::session::ErrorCode::NotUnlocked, "The vault is locked");
            }
            const core::session::Status status =
                session_.change_master_password(current, next, core::crypto::default_kdf_cost());
            if (status.ok()) {
                vaultScreen_->setMasterStrength(passwordScorer().score(next).strength);
            }
            return status;
        },
        this);
    openDialog_ = &dialog;
    const bool changed = dialog.exec() == QDialog::Accepted;
    openDialog_ = nullptr;
    if (changed) {
        toast_->showMessage(Text::tr("Master password changed. Use the new one next time you unlock."), 6000);
    }
}

// --- Recovery key (R6) ---

void AppWindow::recoverMasterPassword() {
    if (working_ || session_.is_unlocked()) {
        return;
    }
    joinWorker();
    ChangeMasterDialog dialog(
        [this](const std::string& code, const std::string& next) {
            const core::session::Status status =
                session_.recover(vaultPath_, code, next, core::crypto::default_kdf_cost());
            if (status.ok()) {
                pendingMasterStrength_ = passwordScorer().score(next).strength;  // only the level is kept
            }
            return status;
        },
        this, ChangeMasterDialog::Mode::Recover);
    // Wrong codes count with wrong passwords: the same growing wait.
    dialog.setWaitAfterWrong([this] { return waitAfterWrong(++failedAttempts_); });
    openDialog_ = &dialog;
    const bool recovered = dialog.exec() == QDialog::Accepted;
    openDialog_ = nullptr;
    if (recovered && session_.is_unlocked()) {
        finishOpen(core::session::Status(), false);
        toast_->showMessage(Text::tr("New master password set."), 5000);
    }
}

void AppWindow::setUpRecoveryKey() {
    if (!session_.is_unlocked() || working_) {
        return;
    }
    const bool replacing = session_.has_recovery_key();
    const auto locked = [] {
        return core::session::Status(core::session::ErrorCode::NotUnlocked, "The vault is locked");
    };
    RecoveryKeyDialog dialog(
        [this, locked](const std::string& master, core::SecretBytes& code) {
            return session_.is_unlocked() ? session_.make_recovery_key(master, core::crypto::default_kdf_cost(), code)
                                          : locked();
        },
        [this, locked] { return session_.is_unlocked() ? session_.save_recovery_key() : locked(); },
        [this] { session_.discard_recovery_key(); }, replacing, this);
    openDialog_ = &dialog;
    const bool saved = dialog.exec() == QDialog::Accepted;
    openDialog_ = nullptr;
    if (saved && session_.is_unlocked()) {
        vaultScreen_->recoveryKeyChanged();
        toast_->showMessage(replacing ? QString(Text::tr("New recovery key saved."))
                                      : QString(Text::tr("Recovery key saved. Keep it safe.")),
                            6000);
    }
}

void AppWindow::removeRecoveryKey() {
    if (!session_.is_unlocked() || working_ || !session_.has_recovery_key()) {
        return;
    }
    RemoveRecoveryDialog dialog(
        [this](const std::string& master) {
            if (!session_.is_unlocked()) {
                return core::session::Status(core::session::ErrorCode::NotUnlocked, "The vault is locked");
            }
            return session_.remove_recovery_key(master);
        },
        this);
    openDialog_ = &dialog;
    const bool removed = dialog.exec() == QDialog::Accepted;
    openDialog_ = nullptr;
    if (removed && session_.is_unlocked()) {
        vaultScreen_->recoveryKeyChanged();
        toast_->showMessage(Text::tr("Recovery key removed."), 5000);
    }
}

// --- Backup and restore (B1) ---

void AppWindow::backupVault() {
    if (!session_.is_unlocked() || working_) {
        return;
    }
    const QString folder = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    const QString name = QString(Text::tr("VAULT backup %1.vault")).arg(QDate::currentDate().toString("yyyy-MM-dd"));
    const QString chosen = QFileDialog::getSaveFileName(this, Text::tr("Back up your vault"), QDir(folder).filePath(name),
                                                        Text::tr("VAULT backups (*.vault)"));
    if (chosen.isEmpty() || !session_.is_unlocked()) {
        return;  // cancelled, or VAULT locked while the window was open
    }
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const core::session::Status status =
        session_.make_backup(std::filesystem::path(chosen.toStdWString()), QDateTime::currentSecsSinceEpoch());
    QApplication::restoreOverrideCursor();
    if (!status.ok()) {
        toast_->showMessage(QString(Text::tr("The backup wasn't saved (%1).")).arg(errorText(status)),
                            7000);
        return;
    }
    applySettings(session_.settings());  // the new "last backup" time, everywhere
    toast_->showMessage(QString(Text::tr("Backup saved: %1")).arg(QFileInfo(chosen).fileName()), 5000);
}

namespace {

// Why a file can't be restored, from a quick look at its first bytes; empty if it looks right.
QString notABackup(const QString& file) {
    const QString name = QFileInfo(file).fileName();
    switch (core::storage::peek_file_kind(std::filesystem::path(file.toStdWString()))) {
        case core::storage::FileKind::Vault:
            return QString();
        case core::storage::FileKind::Missing:
            return QString(Text::tr("VAULT can't read \"%1\". It may have been moved, or be open in another program.")).arg(name);
        case core::storage::FileKind::NewerVault:
            return QString(Text::tr("\"%1\" was made by a newer version of VAULT. Update VAULT to restore it.")).arg(name);
        default:
            return QString(Text::tr("\"%1\" isn't a VAULT backup. Pick a file made with Backup Vault; its name ends in .vault."))
                .arg(name);
    }
}

}  // namespace

void AppWindow::restoreBackup() {
    if (working_) {
        return;
    }
    joinWorker();
    QString folder = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    for (;;) {
        const QString chosen =
            QFileDialog::getOpenFileName(this, Text::tr("Restore a backup"), folder, Text::tr("VAULT backups (*.vault);;All files (*)"));
        if (chosen.isEmpty()) {
            return;
        }
        // A quick look at the file's first bytes, so a wrong file is reported before any password.
        const QString why = notABackup(chosen);
        if (why.isEmpty()) {
            restoreFrom(chosen, false);
            return;
        }
        ConfirmDialog wrong(Text::tr("Not a VAULT backup"), why, Text::tr("Choose another file"), this, Text::tr("Cancel"), false);
        if (wrong.exec() != QDialog::Accepted) {
            return;
        }
        folder = QFileInfo(chosen).absolutePath();  // the picker opens where they looked last
    }
}

void AppWindow::manageBackups() {
    if (working_ || !session_.is_unlocked()) {
        return;
    }
    joinWorker();
    const std::filesystem::path safety = core::VaultSession::before_restore_path(vaultPath_);
    const QString safetyCopy =
        core::VaultSession::exists(safety) ? QString::fromStdWString(safety.wstring()) : QString();
    BackupsDialog dialog(
        session_.settings().backups, safetyCopy,
        [this](const std::string& storedPath) {
            if (!session_.forget_backup(storedPath).ok()) {
                return false;
            }
            applySettings(session_.settings());
            return true;
        },
        [this] { return core::VaultSession::discard_before_restore(vaultPath_); }, this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const BackupsDialog::Choice choice = dialog.choice();
    switch (choice.action) {
        case BackupsDialog::Action::Restore:
            if (const QString why = notABackup(choice.path); !why.isEmpty()) {
                ConfirmDialog wrong(Text::tr("Can't restore this file"), why, Text::tr("Choose another file"), this, Text::tr("Cancel"), false);
                if (wrong.exec() == QDialog::Accepted) {
                    restoreBackup();
                }
                return;
            }
            restoreFrom(choice.path, false);
            return;
        case BackupsDialog::Action::SwitchBack:
            switchBack();
            return;
        case BackupsDialog::Action::PickFile:
            restoreBackup();
            return;
        case BackupsDialog::Action::None:
            return;
    }
}

// ---------------------------------------------------------------------------------------------
// Export and Import (B2)
// ---------------------------------------------------------------------------------------------

// ---------------------------------------------------------------------------------------------
// Appearance (M17)
// ---------------------------------------------------------------------------------------------

std::filesystem::path AppWindow::preferencesPath() const { return vaultPath_.parent_path() / "preferences.txt"; }

std::filesystem::path defaultPreferencesPath() { return defaultVaultPath().parent_path() / "preferences.txt"; }

void AppWindow::loadAppearance() {
    QFile in(QString::fromStdWString(preferencesPath().wstring()));
    if (in.open(QIODevice::ReadOnly)) {
        const QByteArray text = in.read(4096);  // a few short lines; anything longer isn't ours
        appearance_ = core::parse_preferences(std::string_view(text.constData(), static_cast<std::size_t>(text.size())));
    }
    vaultScreen_->settingsPage()->setAppearance(appearance_);
    const QString language = QString::fromStdString(appearance_.language);
    setupScreen_->setLanguage(language);
    unlockScreen_->setLanguage(language);
    applyAppearance();
}

void AppWindow::applyAppearance() {
    motion::setChoice(appearance_.motion);
    const bool windowsLight = QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Light;
    setColourTheme(*qApp, core::use_light_theme(appearance_.theme, windowsLight) ? palette::Theme::Light
                                                                                   : palette::Theme::Dark);
}

bool AppWindow::changeAppearance(const core::Preferences& appearance) {
    const bool newLanguage = appearance.language != appearance_.language;
    appearance_ = appearance;
    applyAppearance();  // at once
    const QString path = QString::fromStdWString(preferencesPath().wstring());
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile out(path);  // written whole, then put in place: never half a file
    const std::string text = core::format_preferences(appearance_);
    if (!out.open(QIODevice::WriteOnly) || out.write(text.data(), static_cast<qint64>(text.size())) < 0 || !out.commit()) {
        toast_->showMessage(Text::tr("Couldn't save the theme choice: it applies until VAULT closes."), 5000);
        return false;
    }
    if (newLanguage && unlocked()) {  // L3: the language is loaded at start
        toastUndo_ = ToastUndo::Restart;
        toast_->showAction(Text::tr("The new language applies when VAULT starts again."), Text::tr("Restart now"), 12000);
    }
    return true;
}

void AppWindow::chooseLanguageLocked(const QString& code) {
    if (code.toStdString() == appearance_.language) {
        return;
    }
    core::Preferences next = appearance_;
    next.language = code.toStdString();
    if (changeAppearance(next)) {
        restartApp();
    }
}

void AppWindow::restartApp() {
    // A new VAULT, told to wait until this one has gone (one VAULT at a time), then this one quits
    // the usual way: locked, everything decrypted wiped.
    if (QProcess::startDetached(QCoreApplication::applicationFilePath(), {QStringLiteral("--restarted")})) {
        quitApp();
    } else {
        toast_->showMessage(Text::tr("VAULT couldn't restart itself. Close it and open it again."), 6000);
    }
}

// ---------------------------------------------------------------------------------------------
// The tray and Windows start-up (M17)
// ---------------------------------------------------------------------------------------------

void AppWindow::startUp(bool startedByWindows) {
    if (startedByWindows && appearance_.start_minimized && Tray::available()) {
        updateTray();  // only the icon by the clock; clicking it opens the Unlock screen
        return;
    }
    shownOnce_ = true;
    showMaximized();  // opens filling the screen; Restore gives the normal size
}

void AppWindow::updateTray() {
    if (tray_ == nullptr) {
        return;
    }
    tray_->setShown(Tray::available() && (appearance_.close_to_tray || !isVisible()));
    tray_->setLockEnabled(unlocked());
}

void AppWindow::showFromTray() {
    if (!shownOnce_) {
        shownOnce_ = true;
        showMaximized();
    } else {
        show();
        setWindowState(windowState() & ~Qt::WindowMinimized);
    }
    raise();
    activateWindow();
    updateTray();
}

void AppWindow::bringToFront() { showFromTray(); }

void AppWindow::hideToTray() {
    hide();
    if (settings_.lock_on_minimize && unlocked()) {
        lock();  // like minimizing; a pop-up says so below instead of a toast nobody sees
    }
    updateTray();
    if (appearance_.notifications && !toldAboutTray_) {
        toldAboutTray_ = true;
        tray_->notify(Text::tr("VAULT is still running"),
                      Text::tr("It's in the notification area by the clock. Quit it from the icon's menu."));
    }
}

void AppWindow::quitApp() {
    quitting_ = true;
    close();
}

void AppWindow::closeEvent(QCloseEvent* event) {
    if (!quitting_ && appearance_.close_to_tray && Tray::available()) {
        event->ignore();  // Minimize to tray on close: hidden, still running
        hideToTray();
        return;
    }
    if (unlocked()) {
        lock();  // wipe the clipboard and everything decrypted before going
    }
    QMainWindow::closeEvent(event);
    tray_->setShown(false);
    QCoreApplication::quit();
}

void AppWindow::exportVault() {
    if (!session_.is_unlocked() || working_) {
        return;
    }
    joinWorker();
    const QString folder = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    const QString name = QString(Text::tr("VAULT export %1.csv")).arg(QDate::currentDate().toString("yyyy-MM-dd"));
    const QString chosen = QFileDialog::getSaveFileName(this, Text::tr("Export your vault (NOT encrypted)"),
                                                        QDir(folder).filePath(name), Text::tr("CSV files (*.csv)"));
    if (chosen.isEmpty() || !session_.is_unlocked()) {
        return;
    }
    const std::filesystem::path target(chosen.toStdWString());
    ExportDialog dialog(
        [this, target](const std::string& master, std::size_t& exported) {
            return session_.export_csv(target, master, exported);
        },
        QFileInfo(chosen).fileName(), session_.data().entries.size(), this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const std::size_t items = dialog.exported();
    toast_->showMessage(Text::tr("Exported %n item(s). Delete the file after use.", nullptr, static_cast<int>(items)),
                        7000);
}

namespace {

// Why a file can't be imported, in plain words.
QString importProblem(core::transfer::ReadError error, std::size_t line, const QString& name) {
    using core::transfer::ReadError;
    switch (error) {
        case ReadError::TooLarge:
            return QString(Text::tr("\"%1\" is larger than 10 MB. A password manager's export is much smaller: is it the "
                           "right file?")).arg(name);
        case ReadError::NotText:
            return QString(Text::tr("\"%1\" isn't a CSV text file. If it's a spreadsheet, save it as \"CSV UTF-8\" first."))
                .arg(name);
        case ReadError::BadCsv:
            return QString(Text::tr("\"%1\" can't be read as CSV: something is wrong on line %2 (a quote that is never "
                           "closed, or text after one).")).arg(name).arg(line);
        case ReadError::TooManyRows:
            return QString(Text::tr("\"%1\" has more than 20,000 rows.")).arg(name);
        case ReadError::NoColumns:
            return QString(Text::tr("\"%1\" doesn't have the columns VAULT needs: its first line must name a password "
                           "column and a name or website column.")).arg(name);
        case ReadError::Empty:
            return QString(Text::tr("\"%1\" has no items, only the column names.")).arg(name);
        case ReadError::None:
            break;
    }
    return QString();
}

}  // namespace

void AppWindow::importData() {
    if (!session_.is_unlocked() || working_) {
        return;
    }
    joinWorker();
    QString folder = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);  // where exports land
    core::transfer::ImportFile file;
    QString chosen;
    for (;;) {
        chosen = QFileDialog::getOpenFileName(this, Text::tr("Import passwords"), folder, Text::tr("CSV files (*.csv);;All files (*)"));
        if (chosen.isEmpty() || !session_.is_unlocked()) {
            return;
        }
        folder = QFileInfo(chosen).absolutePath();
        core::transfer::ReadError error = core::transfer::ReadError::TooLarge;
        if (QFileInfo(chosen).size() <= static_cast<qint64>(core::transfer::kMaxImportBytes)) {
            QFile in(chosen);
            if (!in.open(QIODevice::ReadOnly | QIODevice::Unbuffered)) {
                ConfirmDialog cant(Text::tr("Can't open the file"),
                                   QString(Text::tr("VAULT can't read \"%1\". It may be open in another program."))
                                       .arg(QFileInfo(chosen).fileName()),
                                   Text::tr("Choose another file"), this, Text::tr("Cancel"), false);
                if (cant.exec() != QDialog::Accepted) {
                    return;
                }
                continue;
            }
            QByteArray bytes = in.readAll();  // the passwords, unencrypted: wiped right after reading
            error = core::transfer::read_import(std::string_view(bytes.constData(), static_cast<std::size_t>(bytes.size())),
                                                QDateTime::currentSecsSinceEpoch(), file);
            bytes.fill('\0');
        }
        if (error == core::transfer::ReadError::None) {
            break;
        }
        ConfirmDialog wrong(Text::tr("Can't import this file"), importProblem(error, file.line, QFileInfo(chosen).fileName()),
                            Text::tr("Choose another file"), this, Text::tr("Cancel"), false);
        if (wrong.exec() != QDialog::Accepted) {
            return;
        }
    }

    core::transfer::mark_duplicates(file.items, session_.data().entries);
    ImportDialog dialog(file, session_.data().categories, QFileInfo(chosen).fileName(), this);
    const bool accepted = dialog.exec() == QDialog::Accepted && session_.is_unlocked();
    if (!accepted) {
        core::transfer::wipe_items(file.items);
        return;
    }
    if (!dialog.includeDuplicates()) {
        // The duplicates go (wiped first: they hold passwords too).
        std::vector<core::transfer::ImportedItem> skipped;
        auto keep = std::stable_partition(file.items.begin(), file.items.end(),
                                          [](const core::transfer::ImportedItem& item) { return !item.duplicate; });
        skipped.insert(skipped.end(), std::make_move_iterator(keep), std::make_move_iterator(file.items.end()));
        file.items.erase(keep, file.items.end());
        core::transfer::wipe_items(skipped);
    }
    QApplication::setOverrideCursor(Qt::WaitCursor);
    core::VaultSession::ImportResult result;
    const core::session::Status status = session_.import_items(file.items, QDateTime::currentSecsSinceEpoch(), result);
    QApplication::restoreOverrideCursor();
    core::transfer::wipe_items(file.items);
    if (!status.ok()) {
        toast_->showMessage(QString(Text::tr("Nothing was imported (%1).")).arg(errorText(status)), 7000);
        return;
    }
    vaultScreen_->clearSensitiveData();  // the screens start again from what the vault now holds
    wipeWorkingCopy();
    showVault();

    // The CSV file still holds every password unencrypted.
    const QString name = QFileInfo(chosen).fileName();
    ConfirmDialog remove(Text::tr("Delete the CSV file?"),
                         QString(Text::tr("\"%1\" still holds your passwords unencrypted. Delete it now that they're in "
                                 "VAULT? It is deleted for good, not moved to the Recycle Bin. (On an SSD, Windows "
                                 "can't promise every trace is gone, but nothing can open it any more.)"))
                             .arg(name),
                         Text::tr("Delete file"), this, Text::tr("Keep it"));
    if (remove.exec() == QDialog::Accepted && !QFile::remove(chosen)) {
        ConfirmDialog failed(Text::tr("Couldn't delete the file"),
                             QString(Text::tr("Delete \"%1\" yourself: it holds your passwords unencrypted.")).arg(name), "OK",
                             this, Text::tr("Close"), false);
        failed.exec();
    }
    const std::size_t items = result.credential_ids.size();
    lastImport_ = std::move(result);
    toastUndo_ = ToastUndo::Import;
    toast_->showAction(Text::tr("Imported %n item(s).", nullptr, static_cast<int>(items)), Text::tr("Undo"), 10000);
}

void AppWindow::undoImport() {
    if (!session_.is_unlocked() || lastImport_.credential_ids.empty()) {
        return;
    }
    const core::session::Status status = session_.undo_import(lastImport_);
    lastImport_ = core::VaultSession::ImportResult{};
    vaultScreen_->clearSensitiveData();
    wipeWorkingCopy();
    showVault();
    toast_->showMessage(status.ok() ? QString(Text::tr("Import undone."))
                                    : QString(Text::tr("The import wasn't fully undone (%1)."))
                                          .arg(errorText(status)),
                        5000);
}
void AppWindow::switchBack() {
    const std::filesystem::path safety = core::VaultSession::before_restore_path(vaultPath_);
    if (working_ || !core::VaultSession::exists(safety)) {
        return;
    }
    restoreFrom(QString::fromStdWString(safety.wstring()), true);
}

void AppWindow::restoreFrom(const QString& chosen, bool switchingBack) {
    if (working_) {
        return;
    }
    joinWorker();
    const bool wasUnlocked = session_.is_unlocked();
    const bool replacing = core::VaultSession::exists(vaultPath_);
    const QFileInfo info(chosen);
    const QString changed = QLocale().toString(info.lastModified(), Text::tr("d MMM yyyy, HH:mm"));
    const QString about = switchingBack
                              ? QString(Text::tr("Switch back to your vault from before the restore (last changed %1). Use "
                                        "the master password it had then."))
                                    .arg(changed)
                              : QString(Text::tr("%1, saved %2.")).arg(info.fileName(), changed);
    const std::filesystem::path backup(chosen.toStdWString());

    RestoreBackupDialog dialog(
        [this, backup, wasUnlocked](const RestoreBackupDialog::Input& input,
                                    core::VaultSession::RestoreResult& result) {
            if (wasUnlocked != session_.is_unlocked()) {
                return core::session::Status(core::session::ErrorCode::NotUnlocked, "VAULT locked meanwhile");
            }
            if (wasUnlocked) {
                vaultScreen_->clearSensitiveData();  // nothing of the old vault stays on screen
                wipeWorkingCopy();
            }
            core::VaultSession::RestoreSecret secret;
            secret.backup_password = input.password;
            secret.recovery_code = input.code;
            secret.new_master_password = input.newMaster;
            secret.cost = core::crypto::default_kdf_cost();
            const core::session::Status status =
                session_.restore_backup(backup, vaultPath_, input.current, secret, result);
            if (status.ok()) {
                const std::string& opened = input.code.empty() ? input.password : input.newMaster;
                pendingMasterStrength_ = passwordScorer().score(opened).strength;  // only the level is kept
            } else if (wasUnlocked && session_.is_unlocked()) {
                showVault();  // nothing changed: the vault comes back as it was
            } else if (wasUnlocked) {
                // It failed after the vault was closed (it was put back): unlock it again.
                QTimer::singleShot(0, this, [this] {
                    if (openDialog_ != nullptr) {
                        openDialog_->reject();
                    }
                });
            }
            return status;
        },
        about, wasUnlocked, replacing, this);
    openDialog_ = &dialog;
    const bool restored = dialog.exec() == QDialog::Accepted;
    openDialog_ = nullptr;
    if (restored && session_.is_unlocked()) {
        const std::size_t items = dialog.restoredItems();
        finishOpen(core::session::Status(), false);
        // Undo puts the vault from before back (it is the safety copy now): the same as Switch back.
        const QString count = itemsCount(static_cast<qsizetype>(items));
        if (replacing) {
            toastUndo_ = ToastUndo::Restore;
            toast_->showAction(switchingBack ? QString(Text::tr("Switched back: %1.")).arg(count)
                                             : QString(Text::tr("Backup restored: %1.")).arg(count),
                               Text::tr("Undo"), 8000);
        } else {
            toast_->showMessage(QString(Text::tr("Backup restored: %1.")).arg(count), 6000);
        }
        return;
    }
    if (wasUnlocked && !session_.is_unlocked()) {
        lock();
        unlockScreen_->showProblem(Text::tr("The backup wasn't restored. Your vault is as it was: unlock it again."));
    }
}
void AppWindow::wipeWorkingCopy() {
    for (core::Entry& entry : vault_.entries) {
        core::wipe_secret(entry.title);
        core::wipe_secret(entry.subtitle);
        core::wipe_secret(entry.username);
        core::wipe_secret(entry.url);
        core::wipe_secret(entry.notes);
        for (std::string& tag : entry.tags) {
            core::wipe_secret(tag);
        }
    }
    for (core::Category& category : vault_.categories) {
        core::wipe_secret(category.name);
    }
    vault_ = core::VaultData{};
}

void AppWindow::showVault() {
    vault_ = session_.data();  // the screens' working copy (details only)
    vaultScreen_->loadVault(&vault_, &session_);
    autoLock_.set_times(std::chrono::minutes(settings_.auto_lock_minutes),
                        std::chrono::seconds(settings_.lock_warning_seconds), core::AutoLock::Clock::now());
    autoLockTick_.start();
    titleBar_->setSearchEnabled(true);
    stack_->setCurrentWidget(vaultScreen_);
    sidebarHost_->show();
    placeBanner();
    vaultScreen_->focusList();
    updateTray();
    // M17: once per run, a reminder when a backup is due (nothing about the items, only that).
    if (appearance_.notifications && !backupReminded_ &&
        core::backup_reminder_due(settings_.last_backup_at, QDateTime::currentSecsSinceEpoch(), !vault_.entries.empty())) {
        backupReminded_ = true;
        tray_->notify(Text::tr("Time for a backup"),
                      settings_.last_backup_at == 0
                          ? QString(Text::tr("You haven't backed up your vault yet. Settings > Data & Maintenance > Backup Vault."))
                          : QString(Text::tr("Your last backup is over %1 days old. Settings > Data & Maintenance > Backup Vault."))
                                .arg(core::kBackupReminderDays));
    }
}

void AppWindow::placeBanner() {
    if (stack_->currentWidget() != vaultScreen_) {
        ambient_->setBannerRect({});
        return;
    }
    // From the window's top (behind the search row) down to just past the cards' tops.
    QRect area = vaultScreen_->bannerArea();
    area.translate(vaultScreen_->mapTo(ambient_, QPoint(0, 0)));
    area.setTop(0);
    ambient_->setBannerRect(area);
}

void AppWindow::lock() {
    if (auto* recovery = qobject_cast<RecoveryKeyDialog*>(openDialog_)) {
        recovery->closeNow();  // it would otherwise wait for "I've saved it"
    } else if (openDialog_ != nullptr) {
        openDialog_->reject();  // nothing stays open over the Unlock screen
    }
    autoLockTick_.stop();
    warningShown_ = false;
    if (lockWarning_ != nullptr) {
        lockWarning_->dismiss();
    }
    clipboard_->clearNow();              // wipe a pending password first
    palette_->clear();                   // its lines hold item titles
    titleBar_->setSearchEnabled(false);  // hide and clear the vault search
    vaultScreen_->clearSensitiveData();  // clear first (a pending delete is done), then hide
    wipeWorkingCopy();
    if (!working_) {
        session_.lock();                 // wipes the key and everything decrypted; closes the file
    }
    sidebarHost_->hide();
    showStartScreen();
    placeBanner();  // no banner while locked
    updateTray();
}

void AppWindow::updatePalette() {
    QLineEdit* box = titleBar_->searchBox();
    if (stack_->currentWidget() != vaultScreen_ || !box->hasFocus()) {
        palette_->close();
        return;
    }
    // Under the search box, at least 480 px wide, centred on it.
    const int width = std::max(480, box->width());
    const QPoint below = box->mapTo(palette_->parentWidget(), QPoint(box->width() / 2, box->height() + 8));
    palette_->place(QPoint(below.x() - width / 2, below.y()), width);
    palette_->showEntries(vaultScreen_->paletteEntries(box->text()), Text::tr("Nothing in VAULT matches."));
}

bool AppWindow::eventFilter(QObject* watched, QEvent* event) {
    // Settings → General → Show tooltips off: no tooltip anywhere in VAULT (the event that asks
    // for one is dropped here, before any widget sees it).
    if (event->type() == QEvent::ToolTip && !settings_.show_tooltips) {
        QToolTip::hideText();
        return true;
    }
    // Any use of VAULT (in any of its windows) restarts the auto-lock time. Only the fact that
    // something happened is used, never what was typed.
    switch (event->type()) {
    case QEvent::MouseButtonPress:
    case QEvent::MouseMove:
    case QEvent::KeyPress:
    case QEvent::Wheel:
    case QEvent::TouchBegin:
        if (autoLockTick_.isActive()) {
            autoLock_.activity(core::AutoLock::Clock::now());
            if (warningShown_ && !autoLock_.counts_from_unlock()) {
                updateAutoLock();  // the warning goes at once
            }
        }
        break;
    default:
        break;
    }
    if (watched == titleBar_->searchBox()) {
        switch (event->type()) {
        case QEvent::FocusIn:
            updatePalette();
            break;
        case QEvent::FocusOut:
            palette_->close();  // clicking a palette line keeps the focus here (rows take none)
            break;
        case QEvent::KeyPress:
            if (palette_->handleKey(static_cast<QKeyEvent*>(event))) {
                return true;
            }
            break;
        default:
            break;
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

void AppWindow::resizeEvent(QResizeEvent* event) {
    QMainWindow::resizeEvent(event);
    if (palette_ != nullptr && palette_->isVisible()) {
        updatePalette();
    }
}

void AppWindow::onCopyRequested(const QString& text, bool sensitive, const QString& what) {
    clipboard_->copy(text, sensitive);
    if (!sensitive) {
        toast_->showMessage(what + Text::tr(" copied."));
    }
}

void AppWindow::toggleMaximized() {
    if (isMaximized()) {
        showNormal();
    } else {
        showMaximized();
    }
}

void AppWindow::changeEvent(QEvent* event) {
    if (event->type() == QEvent::WindowStateChange) {
        titleBar_->setMaximized(isMaximized());
        if (isMinimized() && settings_.lock_on_minimize && unlocked()) {
            lockBecause(Text::tr("VAULT locked when it was minimized."));
        }
    }
    QMainWindow::changeEvent(event);
}

// --- Windows frame integration ---
//
// Qt's frameless flag removes the window's frame *styles*, and without them Windows offers
// no snapping (drag to edges, Win+arrows, snap layouts). So on first show we:
//   1. give the window the normal frame styles back (WS_OVERLAPPEDWINDOW),
//   2. answer WM_NCCALCSIZE with "all of the window is content", so Windows draws no frame,
//   3. answer WM_NCHITTEST with what is under the mouse (an edge, the title bar's empty
//      space, the maximize button, or content), so Windows does moving, resizing,
//      snapping, double-click-to-maximize and the snap-layouts menu itself.

void AppWindow::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
#ifdef Q_OS_WIN
    if (!nativeFrameReady_) {
        nativeFrameReady_ = true;
        const auto hwnd = reinterpret_cast<HWND>(winId());  // the native window handle

        LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
        style &= ~static_cast<LONG_PTR>(WS_POPUP);
        style |= WS_OVERLAPPEDWINDOW;  // caption, resizable frame, minimize and maximize boxes
        SetWindowLongPtrW(hwnd, GWL_STYLE, style);
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                     SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);

        requestRoundedCorners(this);  // Windows 11 rounded corners (square when maximized or snapped)

        // Hear when Windows locks or switches user (WM_WTSSESSION_CHANGE), for "Lock with Windows".
        sessionWatched_ = WTSRegisterSessionNotification(hwnd, NOTIFY_FOR_THIS_SESSION) != FALSE;
    }
#endif
}

bool AppWindow::nativeEvent(const QByteArray& eventType, void* message, qintptr* result) {
#ifdef Q_OS_WIN
    if (eventType != QByteArrayLiteral("windows_generic_MSG")) {
        return QMainWindow::nativeEvent(eventType, message, result);
    }
    MSG* msg = static_cast<MSG*>(message);

    switch (msg->message) {
    case WM_WTSSESSION_CHANGE:
        // Windows was locked (Win+L) or this session was switched away from.
        if (settings_.lock_with_windows && unlocked() &&
            (msg->wParam == WTS_SESSION_LOCK || msg->wParam == WTS_CONSOLE_DISCONNECT ||
             msg->wParam == WTS_REMOTE_DISCONNECT)) {
            lockBecause(Text::tr("VAULT locked because Windows was locked."));
        }
        break;

    case WM_POWERBROADCAST:
        if (msg->wParam == PBT_APMSUSPEND && settings_.lock_with_windows && unlocked()) {
            lockBecause(Text::tr("VAULT locked because the PC went to sleep."));
        }
        break;

    case WM_NCCALCSIZE:
        if (msg->wParam == TRUE) {
            // Leave the whole window as content. When maximized, Windows makes the window a bit
            // larger than the screen (to hide the frame), so shrink the content to the work area.
            if (IsZoomed(msg->hwnd)) {
                auto* params = reinterpret_cast<NCCALCSIZE_PARAMS*>(msg->lParam);
                MONITORINFO monitor{};
                monitor.cbSize = sizeof(monitor);
                if (GetMonitorInfoW(MonitorFromWindow(msg->hwnd, MONITOR_DEFAULTTONEAREST), &monitor)) {
                    params->rgrc[0] = monitor.rcWork;
                }
            }
            *result = 0;
            return true;
        }
        break;

    case WM_NCHITTEST: {
        // The mouse position arrives in physical screen pixels.
        POINT point{GET_X_LPARAM(msg->lParam), GET_Y_LPARAM(msg->lParam)};
        ScreenToClient(msg->hwnd, &point);
        RECT client{};
        GetClientRect(msg->hwnd, &client);  // always starts at 0,0

        LRESULT hit = HTCLIENT;
        if (!IsZoomed(msg->hwnd)) {
            // Edges: as wide as Windows' own resize border for this monitor's scaling
            // (about 8 px at 100%). Corners: twice that, so diagonal resizing is easy to hit.
            const UINT dpi = GetDpiForWindow(msg->hwnd);
            const int edge = GetSystemMetricsForDpi(SM_CXSIZEFRAME, dpi)
                             + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
            const int corner = edge * 2;
            const bool left = point.x < edge;
            const bool right = point.x >= client.right - edge;
            const bool top = point.y < edge;
            const bool bottom = point.y >= client.bottom - edge;
            const bool leftCorner = point.x < corner;
            const bool rightCorner = point.x >= client.right - corner;
            const bool topCorner = point.y < corner;
            const bool bottomCorner = point.y >= client.bottom - corner;
            if ((top && leftCorner) || (left && topCorner)) hit = HTTOPLEFT;
            else if ((top && rightCorner) || (right && topCorner)) hit = HTTOPRIGHT;
            else if ((bottom && leftCorner) || (left && bottomCorner)) hit = HTBOTTOMLEFT;
            else if ((bottom && rightCorner) || (right && bottomCorner)) hit = HTBOTTOMRIGHT;
            else if (left) hit = HTLEFT;
            else if (right) hit = HTRIGHT;
            else if (top) hit = HTTOP;
            else if (bottom) hit = HTBOTTOM;
        }
        // The title bar works in layout pixels (physical pixels / display scale).
        const qreal ratio = devicePixelRatioF();
        const QPoint pos(qRound(point.x / ratio), qRound(point.y / ratio));
        if (hit == HTCLIENT) {
            const QPoint inBar = titleBar_->mapFrom(this, pos);
            if (titleBar_->rect().contains(inBar)) {
                switch (titleBar_->hitTest(inBar)) {
                case TitleBar::Hit::Caption: hit = HTCAPTION; break;
                case TitleBar::Hit::MaximizeButton: hit = HTMAXBUTTON; break;
                case TitleBar::Hit::Content: break;
                }
            }
        }
        titleBar_->setMaximizeHovered(hit == HTMAXBUTTON);
        *result = hit;
        return true;
    }

    // The maximize button is "Windows' maximize button" now (that's what shows the snap-layouts
    // menu), so its clicks arrive as non-client messages instead of normal Qt clicks.
    case WM_NCMOUSEMOVE: {
        TRACKMOUSEEVENT track{};
        track.cbSize = sizeof(track);
        track.dwFlags = TME_LEAVE | TME_NONCLIENT;  // ask for WM_NCMOUSELEAVE
        track.hwndTrack = msg->hwnd;
        TrackMouseEvent(&track);
        break;
    }
    case WM_NCMOUSELEAVE:
        titleBar_->setMaximizeHovered(false);
        break;
    case WM_NCLBUTTONDOWN:
    case WM_NCLBUTTONDBLCLK:
        if (msg->wParam == HTMAXBUTTON) {
            *result = 0;  // handled: stop Windows drawing its own classic button
            return true;
        }
        break;
    case WM_NCLBUTTONUP:
        if (msg->wParam == HTMAXBUTTON) {
            toggleMaximized();
            *result = 0;
            return true;
        }
        break;
    default:
        break;
    }
#endif
    return QMainWindow::nativeEvent(eventType, message, result);
}

}  // namespace vault::ui
