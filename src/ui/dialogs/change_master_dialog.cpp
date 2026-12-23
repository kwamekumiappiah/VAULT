#include "ui/dialogs/change_master_dialog.h"

#include <QApplication>
#include <QColor>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

#include "core/master_password.h"
#include "core/password_basics.h"
#include "core/password_generator.h"
#include "core/strength.h"
#include "ui/generator_support.h"
#include "ui/icons.h"
#include "ui/master_input.h"
#include "ui/palette.h"

namespace vault::ui {

ChangeMasterDialog::ChangeMasterDialog(ChangeFn change, QWidget* parent)
    : VaultDialog(parent), change_(std::move(change)) {
    setFixedWidth(440);

    auto* heading = new QLabel("Change master password", this);
    heading->setObjectName("dialogTitle");
    auto* intro = new QLabel("Your credentials stay as they are: only the key that unlocks them is locked again "
                             "with the new password.",
                             this);
    intro->setObjectName("subtitle");
    intro->setWordWrap(true);

    current_ = box("Current master password");
    next_ = box("New master password");
    strengthBar_ = new StrengthBar(this);
    strengthLabel_ = new QLabel(this);
    strengthLabel_->setObjectName("setupNote");
    again_ = box("New master password again");
    needs_ = new QLabel(this);
    needs_->setObjectName("setupNote");
    needs_->setWordWrap(true);
    problem_ = new QLabel(this);
    problem_->setObjectName("setupNote");
    problem_->setProperty("warning", true);
    problem_->setWordWrap(true);
    problem_->hide();

    auto* strengthRow = new QHBoxLayout;
    strengthRow->setSpacing(10);
    strengthRow->addWidget(strengthBar_, 1);
    strengthRow->addWidget(strengthLabel_);

    auto* cancel = new QPushButton("Cancel", this);
    changeButton_ = new QPushButton("Change password", this);
    changeButton_->setObjectName("primaryButton");
    changeButton_->setEnabled(false);
    auto* buttons = new QHBoxLayout;
    buttons->addStretch();
    buttons->addWidget(cancel);
    buttons->addWidget(changeButton_);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 22, 24, 20);
    layout->setSpacing(10);
    layout->addWidget(heading);
    layout->addWidget(intro);
    layout->addSpacing(6);
    layout->addWidget(current_);
    layout->addSpacing(6);
    layout->addWidget(next_);
    layout->addLayout(strengthRow);
    layout->addWidget(again_);
    layout->addWidget(needs_);
    layout->addWidget(problem_);
    layout->addSpacing(8);
    layout->addLayout(buttons);

    for (QLineEdit* edit : {current_, next_, again_}) {
        connect(edit, &QLineEdit::textChanged, this, [this] { update(); });
        connect(edit, &QLineEdit::returnPressed, this, &ChangeMasterDialog::submit);
    }
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(changeButton_, &QPushButton::clicked, this, &ChangeMasterDialog::submit);
    update();
    current_->setFocus();
}

QLineEdit* ChangeMasterDialog::box(const QString& placeholder) {
    auto* edit = new QLineEdit(this);
    edit->setObjectName("passwordEdit");
    edit->setEchoMode(QLineEdit::Password);
    edit->setMaxLength(256);
    edit->setPlaceholderText(placeholder);
    edit->addAction(icon("lock", QColor(palette::kTextMuted), 16), QLineEdit::LeadingPosition);
    spaceOutDots(edit);  // room between the dots, like Setup and the editor
    return edit;
}

// Scored through temporary copies (normalized as they'll be used) that are wiped at once.
void ChangeMasterDialog::update() {
    std::string typed = masterPasswordBytes(next_);
    std::string again = masterPasswordBytes(again_);
    std::string current = masterPasswordBytes(current_);
    const std::size_t length = core::password_basics(typed).length;
    const core::StrengthReport report = passwordScorer().score(typed);
    const bool same = !again.empty() && again == typed;
    const bool different = typed != current;
    core::wipe_secret(typed);
    core::wipe_secret(again);
    const bool haveCurrent = !current.empty();
    core::wipe_secret(current);
    const core::MasterCheck check = core::check_master_password(length, report.strength, same);

    const QColor colour = strengthColor(report.strength);
    strengthBar_->setLevel(length == 0 ? 0 : static_cast<int>(report.strength) + 1, colour, true);
    strengthLabel_->setText(length == 0 ? QString() : strengthName(report.strength));
    strengthLabel_->setStyleSheet(QString("color: %1;").arg(colour.name()));

    QString needs;
    if (!check.long_enough) {
        needs = QString("At least %1 characters.").arg(core::kMinMasterLength);
    } else if (!check.strong_enough) {
        needs = QString("Make it at least %1.").arg(strengthName(core::kMinMasterStrength));
    } else if (!check.matches) {
        needs = "Type the new password again, exactly the same.";
    } else if (!different) {
        needs = "Choose a password different from the current one.";
    }
    needs_->setText(needs);
    needs_->setVisible(!needs.isEmpty() && length > 0);
    changeButton_->setEnabled(haveCurrent && check.ready() && different);
}

void ChangeMasterDialog::submit() {
    if (!changeButton_->isEnabled()) {
        return;
    }
    std::string current = takeMasterPassword(current_);
    std::string next = takeMasterPassword(next_);
    again_->clear();
    problem_->hide();
    changeButton_->setText("Changing…");
    changeButton_->setEnabled(false);
    QApplication::setOverrideCursor(Qt::WaitCursor);
    repaint();  // show "Changing…" before the key derivation (about a second)
    const core::session::Status status = change_(current, next);
    QApplication::restoreOverrideCursor();
    core::wipe_secret(current);
    core::wipe_secret(next);
    changeButton_->setText("Change password");
    if (status.ok()) {
        accept();
        return;
    }
    problem_->setText(status.code() == core::session::ErrorCode::WrongPasswordOrDamaged
                          ? QString("That's not your current master password. Nothing was changed.")
                          : QString("The password wasn't changed (%1).").arg(QString::fromStdString(status.message())));
    problem_->show();
    shakeWidget(current_);
    current_->setFocus();
    update();
}

}  // namespace vault::ui
