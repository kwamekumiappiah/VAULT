#include "ui/dialogs/restore_backup_dialog.h"

#include <QApplication>
#include <QColor>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

#include "core/master_password.h"
#include "core/password_basics.h"
#include "core/password_generator.h"  // wipe_secret
#include "core/recovery_code.h"
#include "core/secret_bytes.h"
#include "core/strength.h"
#include "ui/generator_support.h"
#include "ui/icons.h"
#include "ui/master_input.h"
#include "ui/painting.h"
#include "ui/palette.h"

namespace vault::ui {

namespace {

QLabel* text(const QString& words, const char* objectName, QWidget* parent) {
    auto* label = new QLabel(words, parent);
    label->setObjectName(objectName);
    label->setWordWrap(true);
    return label;
}

QLineEdit* passwordBox(const QString& placeholder, QWidget* parent) {
    auto* box = new QLineEdit(parent);
    box->setObjectName("passwordEdit");
    box->setEchoMode(QLineEdit::Password);
    box->setMaxLength(256);
    box->setPlaceholderText(placeholder);
    box->addAction(icon("lock", QColor(palette::kTextMuted), 16), QLineEdit::LeadingPosition);
    spaceOutDots(box);
    return box;
}

void wipeBox(QLineEdit* box) {
    QString typed = box->text();
    typed.fill(QChar(u'\0'));  // our copy; the box's own goes with clear()
    box->clear();
}

}  // namespace

RestoreBackupDialog::RestoreBackupDialog(RestoreFn restore, const QString& about, bool needsCurrent, bool replacing,
                                         QWidget* parent)
    : VaultDialog(parent), restore_(std::move(restore)), needsCurrent_(needsCurrent) {
    setFixedWidth(470);
    auto* heading = text(replacing ? QString("Restore this backup?") : QString("Restore a backup"), "dialogTitle", this);
    auto* intro = text(
        replacing ? QString("%1\nEverything in your vault is replaced by this backup: changes made since then are lost. "
                            "Your current vault is kept next to it as a safety copy.")
                        .arg(about)
                  : QString("%1\nThis backup becomes your vault on this PC.").arg(about),
        "subtitle", this);

    // What opens the backup: its master password, or its recovery key. Both parts live in one
    // column and only one is shown, so the dialog is always as tall as what is on screen.
    body_ = new QWidget(this);
    passwordPart_ = new QWidget(body_);
    {
        password_ = passwordBox("The backup's master password", passwordPart_);
        password_->setToolTip("The master password the vault had when this backup was made.");
        auto* layout = new QVBoxLayout(passwordPart_);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->addWidget(password_);
    }
    codePart_ = new QWidget(body_);
    {
        code_ = new QLineEdit(codePart_);
        code_->setObjectName("passwordEdit");
        code_->setMaxLength(128);
        code_->setPlaceholderText("The backup's recovery key: XXXX-XXXX-...");
        code_->addAction(icon("key-round", QColor(palette::kTextMuted), 16), QLineEdit::LeadingPosition);
        newMaster_ = passwordBox("A new master password", codePart_);
        again_ = passwordBox("The new master password again", codePart_);
        needs_ = text(QString(), "hint", codePart_);
        needs_->hide();
        auto* layout = new QVBoxLayout(codePart_);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(8);
        layout->addWidget(code_);
        layout->addWidget(newMaster_);
        layout->addWidget(again_);
        layout->addWidget(needs_);
    }
    codePart_->hide();
    switchLink_ = new QPushButton(body_);
    switchLink_->setObjectName("securityLink");
    switchLink_->setCursor(Qt::PointingHandCursor);
    auto* bodyLayout = new QVBoxLayout(body_);
    bodyLayout->setContentsMargins(0, 0, 0, 0);
    bodyLayout->setSpacing(6);
    bodyLayout->addWidget(passwordPart_);
    bodyLayout->addWidget(codePart_);
    bodyLayout->addWidget(switchLink_, 0, Qt::AlignLeft);

    if (needsCurrent_) {
        current_ = passwordBox("Your current master password", this);
        current_->setToolTip("To confirm it's you who replaces this vault.");
    }
    problem_ = text(QString(), "setupNote", this);
    problem_->setProperty("warning", true);
    problem_->hide();

    // Cancel is the default, so Enter never replaces the vault by accident.
    auto* cancel = new QPushButton("Cancel", this);
    cancel->setDefault(true);
    restoreButton_ = new QPushButton("Restore", this);
    restoreButton_->setObjectName(replacing ? "dangerButton" : "primaryButton");
    restoreButton_->setEnabled(false);
    auto* buttons = new QHBoxLayout;
    buttons->addStretch();
    buttons->addWidget(cancel);
    buttons->addWidget(restoreButton_);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 22, 24, 20);
    layout->setSpacing(10);
    layout->addWidget(heading);
    layout->addWidget(intro);
    layout->addSpacing(6);
    layout->addWidget(body_);
    if (current_ != nullptr) {
        layout->addSpacing(4);
        layout->addWidget(text("Confirm with your current master password:", "hint", this));
        layout->addWidget(current_);
    }
    layout->addWidget(problem_);
    layout->addSpacing(8);
    layout->addLayout(buttons);
    layout->addStretch(1);  // extra height goes below the buttons, never between the lines

    for (QLineEdit* box : {password_, code_, newMaster_, again_}) {
        connect(box, &QLineEdit::textChanged, this, &RestoreBackupDialog::update);
    }
    if (current_ != nullptr) {
        connect(current_, &QLineEdit::textChanged, this, &RestoreBackupDialog::update);
    }
    connect(switchLink_, &QPushButton::clicked, this, [this] { setUseCode(!useCode_); });
    connect(restoreButton_, &QPushButton::clicked, this, &RestoreBackupDialog::submit);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    setUseCode(false);
    password_->setFocus();
}

RestoreBackupDialog::~RestoreBackupDialog() {
    for (QLineEdit* box : {password_, code_, newMaster_, again_, current_}) {
        if (box != nullptr) {
            wipeBox(box);
        }
    }
}

void RestoreBackupDialog::setUseCode(bool useCode) {
    const bool changing = useCode != useCode_;
    useCode_ = useCode;
    if (changing) {
        crossFade(body_);  // one way of opening the backup fades into the other
    }
    // What was typed for the other way goes: nothing secret is kept that isn't used.
    if (useCode_) {
        wipeBox(password_);
    } else {
        wipeBox(code_);
        wipeBox(newMaster_);
        wipeBox(again_);
    }
    passwordPart_->setVisible(!useCode_);
    codePart_->setVisible(useCode_);
    switchLink_->setText(useCode_ ? QString("Use the backup's master password instead")
                                  : QString("Forgot the backup's password? Use its recovery key"));
    problem_->hide();
    update();
    layout()->activate();
    adjustSize();
    (useCode_ ? code_ : password_)->setFocus();
}

std::string RestoreBackupDialog::typedCode(bool* complete) const {
    QByteArray typed = code_->text().toUtf8();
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

void RestoreBackupDialog::update() {
    bool ready = true;
    if (needsCurrent_) {
        ready = !current_->text().isEmpty();
    }
    QString needs;
    if (useCode_) {
        bool complete = false;
        std::string code = typedCode(&complete);
        core::wipe_secret(code);
        std::string typed = masterPasswordBytes(newMaster_);
        std::string again = masterPasswordBytes(again_);
        const std::size_t length = core::password_basics(typed).length;
        const core::StrengthReport report = passwordScorer().score(typed);
        const core::MasterCheck check = core::check_master_password(length, report.strength, !again.empty() && again == typed);
        core::wipe_secret(typed);
        core::wipe_secret(again);
        if (!complete && !code_->text().trimmed().isEmpty()) {
            needs = QString("A recovery key is %1 letters and digits, like the one you wrote down.")
                        .arg(core::recovery::kCodeChars);
        } else if (length > 0 && !check.long_enough) {
            needs = QString("The new password needs at least %1 characters.").arg(core::kMinMasterLength);
        } else if (length > 0 && !check.strong_enough) {
            needs = QString("Make the new password at least %1.").arg(strengthName(core::kMinMasterStrength));
        } else if (length > 0 && !check.matches) {
            needs = "Type the new password again, exactly the same.";
        }
        ready = ready && complete && check.ready();
    } else {
        ready = ready && !password_->text().isEmpty();
    }
    if (needs_->text() != needs) {
        needs_->setText(needs);
        needs_->setVisible(!needs.isEmpty());
        layout()->activate();
        adjustSize();
    }
    restoreButton_->setEnabled(ready);
}

void RestoreBackupDialog::submit() {
    if (!restoreButton_->isEnabled()) {
        return;
    }
    Input input;
    if (current_ != nullptr) {
        input.current = takeMasterPassword(current_);
    }
    if (useCode_) {
        input.code = typedCode(nullptr);
        wipeBox(code_);
        input.newMaster = takeMasterPassword(newMaster_);
        wipeBox(again_);
    } else {
        input.password = takeMasterPassword(password_);
    }
    problem_->hide();
    restoreButton_->setText(QString::fromUtf8("Restoring…"));
    restoreButton_->setEnabled(false);
    QApplication::setOverrideCursor(Qt::WaitCursor);
    repaint();  // opening the backup takes a few seconds (Argon2id, more than once)
    core::VaultSession::RestoreResult result;
    const core::session::Status status = restore_(input, result);
    QApplication::restoreOverrideCursor();
    core::wipe_secret(input.current);
    core::wipe_secret(input.password);
    core::wipe_secret(input.code);
    core::wipe_secret(input.newMaster);
    restoreButton_->setText("Restore");
    if (status.ok()) {
        items_ = result.items;
        accept();
        return;
    }

    using core::session::ErrorCode;
    QWidget* shake = nullptr;
    QString problem;
    switch (status.code()) {
    case ErrorCode::WrongPasswordOrDamaged:
        if (result.current_password_wrong) {
            problem = "That's not your current master password. Nothing was changed.";
            shake = current_;
        } else {
            problem = useCode_ ? QString("That recovery key doesn't open this backup. Nothing was changed.")
                               : QString("That's not this backup's master password. Nothing was changed.");
            shake = useCode_ ? static_cast<QWidget*>(code_) : password_;
        }
        break;
    case ErrorCode::Damaged:
        problem = "This file isn't a VAULT backup, or it is damaged. Nothing was changed.";
        break;
    case ErrorCode::NoRecoveryKey:
        problem = "This backup has no recovery key. Use its master password instead.";
        break;
    case ErrorCode::NewerVersion:
        problem = "This backup was made by a newer version of VAULT. Update VAULT to restore it.";
        break;
    case ErrorCode::InUse:
        problem = "The backup is open in another program. Close it and try again.";
        break;
    default:
        problem = QString("The backup wasn't restored (%1). Your vault is as it was.")
                      .arg(QString::fromStdString(status.message()));
        break;
    }
    problem_->setText(problem);
    problem_->show();
    layout()->activate();
    adjustSize();
    update();
    if (shake != nullptr) {
        shakeWidget(shake);
        shake->setFocus();
    }
}

}  // namespace vault::ui
