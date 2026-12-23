#include "ui/dialogs/change_master_dialog.h"
#include "ui/text.h"

#include <QApplication>
#include <QColor>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

#include "core/master_password.h"
#include "core/recovery_code.h"
#include "core/secret_bytes.h"
#include "core/password_basics.h"
#include "core/password_generator.h"
#include "core/strength.h"
#include "ui/generator_support.h"
#include "ui/icons.h"
#include "ui/master_input.h"
#include "ui/palette.h"

namespace vault::ui {

ChangeMasterDialog::ChangeMasterDialog(ChangeFn change, QWidget* parent, Mode mode)
    : VaultDialog(parent), change_(std::move(change)), mode_(mode) {
    setFixedWidth(440);
    const bool recover = mode_ == Mode::Recover;

    auto* heading = new QLabel(recover ? QString(Text::tr("Reset master password")) : QString(Text::tr("Change master password")), this);
    heading->setObjectName("dialogTitle");
    auto* intro = new QLabel(recover ? QString(Text::tr("Type your recovery key, then choose a new master password. Your "
                                               "credentials stay as they are, and the recovery key keeps working."))
                                     : QString(Text::tr("Your credentials stay as they are: only the key that unlocks them is "
                                               "locked again with the new password.")),
                             this);
    intro->setObjectName("subtitle");
    intro->setWordWrap(true);

    if (recover) {
        // The recovery key is typed in the open: it is copied from paper, so seeing it matters
        // more than hiding it (and the Unlock screen is only shown while the vault is locked).
        current_ = new QLineEdit(this);
        current_->setObjectName("recoveryEdit");
        current_->setMaxLength(static_cast<int>(core::recovery::kMaxTypedChars));
        current_->setPlaceholderText(Text::tr("Recovery key: XXXX-XXXX-XXXX-..."));
        current_->addAction(icon("life-buoy", QColor(palette::kTextMuted), 16), QLineEdit::LeadingPosition);
        current_->setAttribute(Qt::WA_InputMethodEnabled, false);  // no suggestions or autocorrect
    } else {
        current_ = box(Text::tr("Current master password"));
    }
    next_ = box(Text::tr("New master password"));
    strengthBar_ = new StrengthBar(this);
    strengthLabel_ = new QLabel(this);
    strengthLabel_->setObjectName("setupNote");
    again_ = box(Text::tr("New master password again"));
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

    auto* cancel = new QPushButton(Text::tr("Cancel"), this);
    changeButton_ = new QPushButton(buttonText(), this);
    changeButton_->setObjectName("primaryButton");
    changeButton_->setEnabled(false);
    waitTimer_ = new QTimer(this);
    waitTimer_->setInterval(1000);
    connect(waitTimer_, &QTimer::timeout, this, &ChangeMasterDialog::tick);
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

QString ChangeMasterDialog::buttonText() const {
    return mode_ == Mode::Recover ? QString(Text::tr("Reset password")) : QString(Text::tr("Change password"));
}

std::string ChangeMasterDialog::typedCode(bool* complete) const {
    QByteArray typed = current_->text().toUtf8();
    core::SecretBytes code;
    const core::recovery::ParseResult result =
        core::recovery::parse_code(std::string_view(typed.constData(), static_cast<std::size_t>(typed.size())), code);
    typed.fill('\0');
    if (complete != nullptr) {
        *complete = result == core::recovery::ParseResult::Ok;
    }
    return result == core::recovery::ParseResult::Ok
               ? std::string(reinterpret_cast<const char*>(code.data()), code.size())
               : std::string();  // `code` wipes itself; the caller wipes the copy
}

// Scored through temporary copies (normalized as they'll be used) that are wiped at once.
void ChangeMasterDialog::update() {
    std::string typed = masterPasswordBytes(next_);
    std::string again = masterPasswordBytes(again_);
    const std::size_t length = core::password_basics(typed).length;
    const core::StrengthReport report = passwordScorer().score(typed);
    const bool same = !again.empty() && again == typed;
    bool haveCurrent = false;
    bool different = true;
    QString codeNeeds;
    if (mode_ == Mode::Recover) {
        std::string code = typedCode(&haveCurrent);
        core::wipe_secret(code);
        if (!haveCurrent && !current_->text().trimmed().isEmpty()) {
            codeNeeds = QString(Text::tr("A recovery key is %1 letters and digits, like the one you wrote down."))
                            .arg(core::recovery::kCodeChars);
        }
    } else {
        std::string current = masterPasswordBytes(current_);
        different = typed != current;
        haveCurrent = !current.empty();
        core::wipe_secret(current);
    }
    core::wipe_secret(typed);
    core::wipe_secret(again);
    const core::MasterCheck check = core::check_master_password(length, report.strength, same);

    const QColor colour = strengthColor(report.strength);
    strengthBar_->setLevel(length == 0 ? 0 : static_cast<int>(report.strength) + 1, colour, true);
    strengthLabel_->setText(length == 0 ? QString() : strengthName(report.strength));
    strengthLabel_->setStyleSheet(QString("color: %1;").arg(colour.name()));

    QString needs;
    if (!codeNeeds.isEmpty()) {
        needs = codeNeeds;
    } else if (!check.long_enough) {
        needs = QString(Text::tr("At least %1 characters.")).arg(core::kMinMasterLength);
    } else if (!check.strong_enough) {
        needs = QString(Text::tr("Make it at least %1.")).arg(strengthName(core::kMinMasterStrength));
    } else if (!check.matches) {
        needs = Text::tr("Type the new password again, exactly the same.");
    } else if (!different) {
        needs = Text::tr("Choose a password different from the current one.");
    }
    needs_->setText(needs);
    needs_->setVisible(!needs.isEmpty() && (length > 0 || !codeNeeds.isEmpty()));
    changeButton_->setEnabled(waitLeft_ == 0 && haveCurrent && check.ready() && different);
}

void ChangeMasterDialog::submit() {
    if (!changeButton_->isEnabled()) {
        return;
    }
    std::string current;
    if (mode_ == Mode::Recover) {
        current = typedCode(nullptr);
        QString typed = current_->text();
        typed.fill(QChar(u'\0'));  // our copy; the box's own goes with clear()
        current_->clear();
    } else {
        current = takeMasterPassword(current_);
    }
    std::string next = takeMasterPassword(next_);
    again_->clear();
    problem_->hide();
    changeButton_->setText(mode_ == Mode::Recover ? Text::tr("Resetting…") : Text::tr("Changing…"));
    changeButton_->setEnabled(false);
    QApplication::setOverrideCursor(Qt::WaitCursor);
    repaint();  // show "Changing…" before the key derivation (about a second)
    const core::session::Status status = change_(current, next);
    QApplication::restoreOverrideCursor();
    core::wipe_secret(current);
    core::wipe_secret(next);
    changeButton_->setText(buttonText());
    if (status.ok()) {
        accept();
        return;
    }
    const bool wrong = status.code() == core::session::ErrorCode::WrongPasswordOrDamaged;
    if (mode_ == Mode::Recover) {
        problem_->setText(wrong ? QString(Text::tr("That recovery key doesn't open this vault. Check it against the one you "
                                          "wrote down."))
                          : status.code() == core::session::ErrorCode::NoRecoveryKey
                              ? QString(Text::tr("This vault has no recovery key."))
                              : QString(Text::tr("The password wasn't reset (%1).")).arg(errorText(status)));
    } else {
        problem_->setText(wrong ? QString(Text::tr("That's not your current master password. Nothing was changed."))
                                : QString(Text::tr("The password wasn't changed (%1)."))
                                      .arg(errorText(status)));
    }
    problem_->show();
    shakeWidget(current_);
    current_->setFocus();
    if (wrong && waitAfterWrong_) {
        waitLeft_ = waitAfterWrong_();
        if (waitLeft_ > 0) {
            tick();
            waitTimer_->start();
        }
    }
    update();
}

void ChangeMasterDialog::tick() {
    if (waitLeft_ <= 0) {
        waitTimer_->stop();
        changeButton_->setText(buttonText());
        update();
        return;
    }
    changeButton_->setText(QString(Text::tr("Try again in %1 s")).arg(waitLeft_));
    --waitLeft_;
    changeButton_->setEnabled(false);
}

}  // namespace vault::ui
