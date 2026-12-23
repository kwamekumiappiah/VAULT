#pragma once

#include <QString>

#include <functional>
#include <string>

#include "core/vault_session.h"
#include "ui/dialogs/dialog_frame.h"

class QLabel;
class QLineEdit;
class QPushButton;

namespace vault::ui {

// Restore Backup (B1): replaces the vault with a backup the person picked.
//
// It asks for what opens the backup: its master password, or (the link below the box) its
// recovery key plus a new master password for the restored vault; switching between the two
// cross-fades (kFast). While a vault is open it also asks for the current master password, so
// it is the vault's owner who decides to replace it. The red Restore button stays off until
// everything needed is typed; Cancel is the default button.
//
// `restore` gets the typed values once (the boxes are emptied first; the strings are wiped right
// after). A wrong password keeps the dialog open, says which one was wrong and shakes that box;
// success closes it.
class RestoreBackupDialog : public VaultDialog {
    Q_OBJECT

public:
    struct Input {
        std::string current;     // the current master password ("" when no vault is open)
        std::string password;    // the backup's master password ("" when using its recovery key)
        std::string code;        // the backup's recovery code, canonical ("" when using its password)
        std::string newMaster;   // the restored vault's new master password (with the code only)
    };
    using RestoreFn = std::function<core::session::Status(const Input& input, core::VaultSession::RestoreResult& result)>;

    // `about` names the backup ("VAULT backup 2026-12-20.vault, saved 20 Dec 2026, 14:05").
    // `needsCurrent`: a vault is open now. `replacing`: there is a vault file to replace.
    RestoreBackupDialog(RestoreFn restore, const QString& about, bool needsCurrent, bool replacing,
                        QWidget* parent);
    ~RestoreBackupDialog() override;

    // After success: how many credentials the restored vault has.
    [[nodiscard]] std::size_t restoredItems() const { return items_; }

private:
    void setUseCode(bool useCode);
    void update();
    void submit();
    [[nodiscard]] std::string typedCode(bool* complete) const;

    RestoreFn restore_;
    bool needsCurrent_ = false;
    bool useCode_ = false;
    std::size_t items_ = 0;
    QWidget* body_ = nullptr;
    QWidget* passwordPart_ = nullptr;  // the backup's master password
    QWidget* codePart_ = nullptr;      // its recovery key + a new master password
    QLineEdit* password_ = nullptr;
    QLineEdit* code_ = nullptr;
    QLineEdit* newMaster_ = nullptr;
    QLineEdit* again_ = nullptr;
    QLabel* needs_ = nullptr;
    QPushButton* switchLink_ = nullptr;
    QLineEdit* current_ = nullptr;
    QLabel* problem_ = nullptr;
    QPushButton* restoreButton_ = nullptr;
};

}  // namespace vault::ui
