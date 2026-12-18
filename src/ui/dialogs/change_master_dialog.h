#pragma once

#include <functional>
#include <string>

#include "core/vault_session.h"
#include "ui/dialogs/dialog_frame.h"

class QLabel;
class QLineEdit;
class QPushButton;

namespace vault::ui {

class StrengthBar;

// Settings → Security & Privacy → "Change master password": the current password, a new one
// (same rules as Setup: core::check_master_password, with a live strength bar) and the new one
// again. Change hands both passwords to `change` once (the boxes are emptied at once; the strings
// are wiped right after). A wrong current password keeps the dialog open; success closes it.
class ChangeMasterDialog : public VaultDialog {
    Q_OBJECT

public:
    using ChangeFn = std::function<core::session::Status(const std::string& current, const std::string& next)>;
    ChangeMasterDialog(ChangeFn change, QWidget* parent);

private:
    QLineEdit* box(const QString& placeholder);
    void update();
    void submit();

    ChangeFn change_;
    QLineEdit* current_ = nullptr;
    QLineEdit* next_ = nullptr;
    QLineEdit* again_ = nullptr;
    StrengthBar* strengthBar_ = nullptr;
    QLabel* strengthLabel_ = nullptr;
    QLabel* needs_ = nullptr;
    QLabel* problem_ = nullptr;
    QPushButton* changeButton_ = nullptr;
};

}  // namespace vault::ui
