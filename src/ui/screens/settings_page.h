#pragma once

#include <QList>
#include <QStringList>
#include <QWidget>
#include <vector>

#include "core/entry.h"
#include "core/preferences.h"
#include "core/settings.h"

class QButtonGroup;
class QComboBox;
class QFrame;
class QLabel;
class QPushButton;
class QStackedWidget;
class QVBoxLayout;

namespace vault::ui {

class ToggleSwitch;

// The Settings page (docs/design/reference/settings.png), shown in place of the vault's columns
// when "Settings" is chosen in the sidebar. Three columns, lined up with the vault's:
// the sections (General, Security & Privacy, Auto-Lock, ...) | the chosen section |
// Theme & Appearance and Data & Maintenance.
//
// Only real settings can be changed: auto-lock, the warning before it, locking with Windows,
// the clipboard clear time and the default category. Parts that arrive in later milestones are
// shown disabled with the milestone they come in, never as working controls. Settings hold no
// secrets; they are kept in memory until storage (M14).
class SettingsPage : public QWidget {
    Q_OBJECT

public:
    explicit SettingsPage(QWidget* parent = nullptr);

    void setSettings(const core::Settings& settings);  // fills the controls (no signal)
    // M17: the theme and animations (kept outside the vault: see core/preferences.h). No signal.
    void setAppearance(const core::Preferences& appearance);
    void setStartWithWindows(bool on);  // what Windows' start-up list says (no signal)
    void setCategories(const std::vector<core::Category>& categories);  // for "Default category"
    void setPresetNames(const QStringList& names);  // your saved generator presets, for "Start with"
    QList<QWidget*> glassPanels() const;
    void setRightColumnVisible(bool visible);  // hidden on narrow windows, like the dashboard
    void showFirstSection();                   // General, when the page opens

    // S2: what the Ctrl+K palette finds here.
    struct SearchTarget {
        int section = 0;      // its Settings page
        QString sectionName;  // "Security & Privacy"
        QString title;        // the setting's name
        QString hint;         // its description
        QString icon;
        QString words;        // other words people may type for it
        QWidget* row = nullptr;
    };
    std::vector<SearchTarget> searchTargets() const;  // every setting, page by page
    struct SectionTarget {
        int index = 0;
        QString name;
        QString about;
        QString icon;
    };
    static std::vector<SectionTarget> sections();
    void showSectionAt(int index);
    // Opens `section`, scrolls `row` (from searchTargets) into view and glows over it briefly.
    void showSetting(int section, QWidget* row);
    void showSecuritySection();                // Security & Privacy (the Security Center's Quick Action)
    // Whether the vault has a recovery key (R6): the row offers Set up…, or Replace… and Remove.
    void setRecoveryKey(bool hasKey);

signals:
    void settingsChanged(const vault::core::Settings& settings);
    void changeMasterPasswordRequested();  // Security & Privacy → Master password → Change…
    void recoveryKeyRequested();           // Security & Privacy → Recovery key → Set up… / Replace…
    void removeRecoveryKeyRequested();     // Security & Privacy → Recovery key → Remove
    void backupRequested();                // Data & Maintenance → Backup Vault (B1)
    void restoreRequested();               // Data & Maintenance → Restore Backup (B1)
    void manageBackupsRequested();         // Data & Maintenance → Manage Backups (B1)
    void exportRequested();                // Data & Maintenance → Export Vault (B2)
    void appearanceChanged(const vault::core::Preferences& appearance);  // theme, animations, tray (M17)
    void startWithWindowsChanged(bool on);                               // Application → Start with Windows
    void importRequested();                // Data & Maintenance → Import Data (B2)

private:
    enum class Section { General, Security, AutoLock, Generator, Backup, Appearance, Advanced, About };

    QFrame* buildSectionsCard();
    QFrame* buildContentCard();
    QWidget* buildRightColumn();
    QWidget* buildGeneral();
    QWidget* buildSecurity();
    QWidget* buildAutoLock();
    QWidget* buildGenerator();
    QWidget* buildAdvanced();
    void fillPresetChoices();
    QWidget* buildComingLater(const QString& text);
    QWidget* buildAppearance();
    QWidget* buildAbout();
    void showSection(int index, bool animate);
    void fillCategoryChoices();
    void syncEnabled();  // e.g. no warning choice while auto-lock is "Never"
    void changed();      // read the controls, tidy the values and tell the app

    core::Settings settings_;
    std::vector<core::Category> categories_;

    QFrame* sectionsCard_ = nullptr;
    QFrame* contentCard_ = nullptr;
    QWidget* rightColumn_ = nullptr;
    QList<QWidget*> rightCards_;
    QButtonGroup* sections_ = nullptr;
    QLabel* contentIcon_ = nullptr;
    QLabel* contentTitle_ = nullptr;
    QLabel* contentSubtitle_ = nullptr;
    QStackedWidget* pages_ = nullptr;

    QComboBox* autoLock_ = nullptr;
    QComboBox* warning_ = nullptr;
    QComboBox* countFrom_ = nullptr;  // last use (idle) or unlock (fixed session)
    ToggleSwitch* withWindows_ = nullptr;
    QComboBox* clipboard_ = nullptr;
    QComboBox* defaultCategory_ = nullptr;
    QComboBox* revealHide_ = nullptr;
    ToggleSwitch* lockOnMinimize_ = nullptr;
    ToggleSwitch* rememberSearches_ = nullptr;
    ToggleSwitch* keepOldPasswords_ = nullptr;  // D1
    ToggleSwitch* showTooltips_ = nullptr;
    // M17: Appearance
    core::Preferences appearance_;
    std::vector<QPushButton*> themeTiles_;  // Light, System, Dark (the right column)
    QComboBox* themeMode_ = nullptr;        // the same choice, in the Appearance section
    QComboBox* animations_ = nullptr;
    QComboBox* language_ = nullptr;  // L3: "system" or a code from core::kLanguages
    ToggleSwitch* startWithWindows_ = nullptr;  // Application (M17)
    ToggleSwitch* startMinimized_ = nullptr;
    ToggleSwitch* notifications_ = nullptr;
    ToggleSwitch* closeToTray_ = nullptr;
    bool fillingAppearance_ = false;
    void chooseAppearance(const core::Preferences& appearance);  // shows it and says so (the signal)
    ToggleSwitch* websiteIcons_ = nullptr;  // W2
    ToggleSwitch* recentGenerations_ = nullptr;
    QComboBox* recentMinutes_ = nullptr;
    QComboBox* generatorPreset_ = nullptr;
    QComboBox* passwordLength_ = nullptr;
    QComboBox* passphraseWords_ = nullptr;
    QWidget* resetConfirm_ = nullptr;  // "Reset every setting?" with Cancel / Reset
    QPushButton* setUpRecovery_ = nullptr;   // "Set up…" or "Replace…"
    QPushButton* removeRecovery_ = nullptr;  // shown only while there is one
    QLabel* recoveryHint_ = nullptr;
    QWidget* lastBackup_ = nullptr;  // B1: "Last backup: 3 days ago" under the data rows
    QLabel* lastBackupIcon_ = nullptr;
    QLabel* lastBackupText_ = nullptr;
    void showLastBackup(bool animate);
    QStringList presetNames_;
    bool filling_ = false;  // setSettings is filling the controls: don't report changes
};

}  // namespace vault::ui
