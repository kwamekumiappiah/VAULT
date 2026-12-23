#pragma once

#include <functional>
#include <string>

#include "core/vault_session.h"
#include "ui/dialogs/dialog_frame.h"

class QLabel;
class QLineEdit;
class QPushButton;
class QTimer;

namespace vault::ui {

class StrengthBar;

// A new master password, in one of two ways:
//
//   Mode::Change   Settings → Security & Privacy → "Change master password": the current
//                  password, a new one and the new one again.
//   Mode::Recover  Unlock → "Forgot master password?" (R6): the recovery key instead of the
//                  current password. Typing it is forgiving (core::recovery::parse_code).
//
// The new password follows the same rules as Setup (core::check_master_password, with a live
// strength bar). The button hands the first box (the current password, or the canonical recovery
// code) and the new password to `change` once: the boxes are emptied at once and the strings are
// wiped right after. A wrong current password or code keeps the dialog open; success closes it.
class ChangeMasterDialog : public VaultDialog {
    Q_OBJECT

public:
    enum class Mode { Change, Recover };
    using ChangeFn = std::function<core::session::Status(const std::string& current, const std::string& next)>;
    // After a wrong current password or code: how many seconds to wait before the next try
    // (the same growing wait as on the Unlock screen). Without one there is no wait.
    using WaitFn = std::function<int()>;

    ChangeMasterDialog(ChangeFn change, QWidget* parent, Mode mode = Mode::Change);
    void setWaitAfterWrong(WaitFn wait) { waitAfterWrong_ = std::move(wait); }

private:
    QLineEdit* box(const QString& placeholder);
    void update();
    void submit();
    void tick();  // the "try again" countdown
    [[nodiscard]] QString buttonText() const;
    // Recover mode: the recovery code in the first box, canonical (empty if it isn't one).
    [[nodiscard]] std::string typedCode(bool* complete) const;

    ChangeFn change_;
    WaitFn waitAfterWrong_;
    Mode mode_;
    QLineEdit* current_ = nullptr;
    QLineEdit* next_ = nullptr;
    QLineEdit* again_ = nullptr;
    StrengthBar* strengthBar_ = nullptr;
    QLabel* strengthLabel_ = nullptr;
    QLabel* needs_ = nullptr;
    QLabel* problem_ = nullptr;
    QPushButton* changeButton_ = nullptr;
    QTimer* waitTimer_ = nullptr;
    int waitLeft_ = 0;
};

}  // namespace vault::ui
