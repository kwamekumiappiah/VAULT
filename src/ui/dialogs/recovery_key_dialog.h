#pragma once

#include <QString>

#include <functional>
#include <string>

#include "core/secret_bytes.h"
#include "core/vault_session.h"
#include "ui/dialogs/dialog_frame.h"

class QLabel;
class QLineEdit;
class QPushButton;

namespace vault::ui {

class ToggleSwitch;

// Set up (or replace) the recovery key (R6), in two steps:
//   1. the current master password, so nobody at an unlocked PC can quietly add a way in;
//   2. the new code, shown once, with Copy, an "I've saved it" switch that Done waits for, and
//      Cancel.
// `make` gets the master password once (the box is emptied at once; the string is wiped right
// after) and fills the canonical code (core::recovery). The key is only made in memory then:
// Done calls `save` to write it, and Cancel (or Esc, ✕, locking) calls `discard`, so a code the
// person backed out of never works, and when replacing, the old one keeps working.
// The dialog only ever holds the code in SecretBytes and in the label showing it; both are wiped
// when it closes, and the clipboard is cleared too if it still holds the code.
//
// One limit (as for every secret Qt shows): Qt keeps its own copy of the label's text while it
// is shown. Clearing the label releases it.
class RecoveryKeyDialog : public VaultDialog {
    Q_OBJECT

public:
    using MakeFn = std::function<core::session::Status(const std::string& masterPassword, core::SecretBytes& code)>;
    using SaveFn = std::function<core::session::Status()>;
    using DiscardFn = std::function<void()>;
    RecoveryKeyDialog(MakeFn make, SaveFn save, DiscardFn discard, bool replacing, QWidget* parent);
    ~RecoveryKeyDialog() override;

    void done(int result) override;
    // VAULT is locking: wipes the code off the screen at once, then closes (as Cancel).
    void closeNow();

private:
    void submit();
    void finish();  // Done: save, then close
    void showCode(const core::SecretBytes& code);
    void wipeCode();

    MakeFn make_;
    SaveFn save_;
    DiscardFn discard_;
    bool made_ = false;   // a key is waiting in the session (step 2)
    bool saved_ok_ = false;
    QWidget* body_ = nullptr;      // holds the two steps
    QWidget* askStep_ = nullptr;   // 1: the master password
    QWidget* codeStep_ = nullptr;  // 2: the code
    QLineEdit* master_ = nullptr;
    QLabel* problem_ = nullptr;
    QPushButton* createButton_ = nullptr;
    QLabel* code_ = nullptr;
    QPushButton* copyButton_ = nullptr;
    ToggleSwitch* saved_ = nullptr;
    QPushButton* doneButton_ = nullptr;
    QLabel* saveProblem_ = nullptr;
    QString copyText_;  // the code as one line, for Copy (and to recognise it on the clipboard)
};

// Settings → Recovery key → Remove: asks for the master password first, so removing the way back
// in is a decision of the vault's owner, not of whoever is at an unlocked PC. `remove` gets the
// password once (the box is emptied at once; the string is wiped right after). A wrong password
// keeps the dialog open and changes nothing; success closes it.
class RemoveRecoveryDialog : public VaultDialog {
    Q_OBJECT

public:
    using RemoveFn = std::function<core::session::Status(const std::string& masterPassword)>;
    RemoveRecoveryDialog(RemoveFn remove, QWidget* parent);

private:
    void submit();

    RemoveFn remove_;
    QLineEdit* master_ = nullptr;
    QLabel* problem_ = nullptr;
    QPushButton* removeButton_ = nullptr;
};

}  // namespace vault::ui
