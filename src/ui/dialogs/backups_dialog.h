#pragma once

#include <functional>
#include <vector>

#include <QDateTime>
#include <QString>

#include "core/settings.h"
#include "ui/dialogs/dialog_frame.h"

class QLabel;
class QVBoxLayout;
class QWidget;

namespace vault::ui {

// Settings -> Data & Maintenance -> Manage backups (B1). Shows, without changing anything itself:
//   1. the safety copy of the vault from before the last restore, with Switch back and Delete;
//   2. the backups made with Backup Vault (settings().backups), each with Restore, Show in folder
//      and Forget (off the list; the file stays);
//   3. "Restore from another file..." for a backup made elsewhere.
// Restore, Switch back and "another file" close the dialog with choice() set: the window then
// runs the usual restore (passwords, checks). Forget and Delete happen at once, through the
// functions passed in.
class BackupsDialog : public VaultDialog {
    Q_OBJECT

public:
    enum class Action { None, Restore, SwitchBack, PickFile };
    struct Choice {
        Action action = Action::None;
        QString path;  // Restore: the backup file
    };
    // forget(path as stored): takes a backup off the list; true if it worked.
    using ForgetFn = std::function<bool(const std::string& storedPath)>;
    // discard(): deletes the safety copy; true if it is gone.
    using DiscardFn = std::function<bool()>;

    // `safetyCopy`: the safety copy's file, or empty if there is none.
    BackupsDialog(const std::vector<core::BackupRecord>& backups, const QString& safetyCopy, ForgetFn forget,
                  DiscardFn discard, QWidget* parent);

    [[nodiscard]] Choice choice() const { return choice_; }

private:
    void choose(Action action, const QString& path = QString());
    void buildSafetyPart();
    QWidget* backupRow(const core::BackupRecord& backup);
    void forgetRow(QWidget* row, const std::string& storedPath);
    void showEmptyList();

    ForgetFn forget_;
    DiscardFn discard_;
    QString safetyCopy_;
    Choice choice_;
    QWidget* safetyPart_ = nullptr;
    QVBoxLayout* listLayout_ = nullptr;
    QLabel* emptyList_ = nullptr;
    QLabel* problem_ = nullptr;
    int rows_ = 0;
};

}  // namespace vault::ui
