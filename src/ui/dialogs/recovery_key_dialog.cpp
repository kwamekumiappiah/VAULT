#include "ui/dialogs/recovery_key_dialog.h"
#include "ui/text.h"

#include <QApplication>
#include <QClipboard>
#include <QColor>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

#include "core/password_generator.h"  // wipe_secret
#include "core/recovery_code.h"
#include "ui/icons.h"
#include "ui/master_input.h"
#include "ui/painting.h"
#include "ui/palette.h"
#include "ui/widgets/toggle_switch.h"

namespace vault::ui {

namespace {

QLabel* text(const QString& words, const char* objectName, QWidget* parent) {
    auto* label = new QLabel(words, parent);
    label->setObjectName(objectName);
    label->setWordWrap(true);
    return label;
}

// Overwrites a QString's characters before it is dropped (the code is a secret).
void wipeString(QString& value) {
    value.fill(QChar(u'\0'));
    value.clear();
}

}  // namespace

RecoveryKeyDialog::RecoveryKeyDialog(MakeFn make, SaveFn save, DiscardFn discard, bool replacing, QWidget* parent)
    : VaultDialog(parent), make_(std::move(make)), save_(std::move(save)), discard_(std::move(discard)) {
    setFixedWidth(460);
    // Both steps live in one column and only one is shown, so the dialog is always exactly as tall
    // as the step on screen (a QStackedWidget would size both to one height and squeeze the taller
    // step's wrapped text).
    body_ = new QWidget(this);

    // --- Step 1: the master password ---
    askStep_ = new QWidget(body_);
    QWidget* ask = askStep_;
    {
        auto* heading = text(replacing ? QString(Text::tr("Replace recovery key")) : QString(Text::tr("Set up a recovery key")),
                             "dialogTitle", ask);
        auto* intro = text(replacing ? QString(Text::tr("VAULT makes a new recovery key. The old one stops working at once, "
                                               "so throw away wherever you kept it."))
                                     : QString(Text::tr("A recovery key is a long code that opens your vault if you ever "
                                               "forget the master password. VAULT shows it once: write it down or "
                                               "print it, and keep it somewhere safe, away from this PC.")),
                           "subtitle", ask);
        master_ = new QLineEdit(ask);
        master_->setObjectName("passwordEdit");
        master_->setEchoMode(QLineEdit::Password);
        master_->setMaxLength(256);
        master_->setPlaceholderText(Text::tr("Your master password"));
        master_->addAction(icon("lock", QColor(palette::kTextMuted), 16), QLineEdit::LeadingPosition);
        spaceOutDots(master_);
        problem_ = text(QString(), "setupNote", ask);
        problem_->setProperty("warning", true);
        problem_->hide();

        auto* cancel = new QPushButton(Text::tr("Cancel"), ask);
        createButton_ = new QPushButton(replacing ? QString(Text::tr("Make new key")) : QString(Text::tr("Make recovery key")), ask);
        createButton_->setObjectName("primaryButton");
        createButton_->setEnabled(false);
        auto* buttons = new QHBoxLayout;
        buttons->addStretch();
        buttons->addWidget(cancel);
        buttons->addWidget(createButton_);

        auto* layout = new QVBoxLayout(ask);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(10);
        layout->addWidget(heading);
        layout->addWidget(intro);
        layout->addSpacing(6);
        layout->addWidget(master_);
        layout->addWidget(problem_);
        layout->addSpacing(8);
        layout->addLayout(buttons);

        connect(master_, &QLineEdit::textChanged, this,
                [this] { createButton_->setEnabled(!master_->text().isEmpty()); });
        connect(master_, &QLineEdit::returnPressed, this, &RecoveryKeyDialog::submit);
        connect(createButton_, &QPushButton::clicked, this, &RecoveryKeyDialog::submit);
        connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    }

    // --- Step 2: the code, once ---
    codeStep_ = new QWidget(body_);
    QWidget* show = codeStep_;
    {
        auto* heading = text(Text::tr("Your recovery key"), "dialogTitle", show);
        auto* intro = text(Text::tr("Write it down or print it now: VAULT won't show it again. Anyone with this code can open "
                           "your vault, so keep it as safe as you would a house key, and not on this PC.\n"
                           "Nothing is saved until you press Done; Cancel throws this code away."),
                           "subtitle", show);
        code_ = new QLabel(show);
        code_->setObjectName("recoveryCode");
        code_->setAlignment(Qt::AlignCenter);
        code_->setTextInteractionFlags(Qt::NoTextInteraction);  // Copy is the one way out, so it can be cleared
        copyButton_ = new QPushButton(icon("copy", QColor(palette::kColorSky), 16), Text::tr("Copy"), show);
        copyButton_->setCursor(Qt::PointingHandCursor);
        copyButton_->setToolTip(Text::tr("Copies the code, e.g. to paste into a document you print. VAULT clears the "
                                "clipboard when you close this window."));
        auto* copyRow = new QHBoxLayout;
        copyRow->addStretch();
        copyRow->addWidget(copyButton_);

        saved_ = new ToggleSwitch(show);
        auto* savedText = text(Text::tr("I've saved my recovery key somewhere safe"), "confirmLabel", show);
        auto* savedRow = new QHBoxLayout;
        savedRow->setSpacing(10);
        savedRow->addWidget(saved_);
        savedRow->addWidget(savedText, 1);

        saveProblem_ = text(QString(), "setupNote", show);
        saveProblem_->setProperty("warning", true);
        saveProblem_->hide();

        auto* cancel = new QPushButton(Text::tr("Cancel"), show);
        cancel->setToolTip(replacing ? QString(Text::tr("Throw this code away. Your current recovery key keeps working."))
                                     : QString(Text::tr("Throw this code away. No recovery key is set up.")));
        doneButton_ = new QPushButton(Text::tr("Done"), show);
        doneButton_->setObjectName("primaryButton");
        doneButton_->setEnabled(false);
        auto* buttons = new QHBoxLayout;
        buttons->addStretch();
        buttons->addWidget(cancel);
        buttons->addWidget(doneButton_);
        connect(cancel, &QPushButton::clicked, this, &QDialog::reject);

        auto* layout = new QVBoxLayout(show);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(10);
        layout->addWidget(heading);
        layout->addWidget(intro);
        layout->addSpacing(4);
        layout->addWidget(code_);
        layout->addLayout(copyRow);
        layout->addLayout(savedRow);
        layout->addWidget(saveProblem_);
        layout->addSpacing(8);
        layout->addLayout(buttons);

        connect(copyButton_, &QPushButton::clicked, this, [this] {
            QGuiApplication::clipboard()->setText(copyText_);
            copyButton_->setText(Text::tr("Copied"));
        });
        connect(saved_, &ToggleSwitch::toggled, doneButton_, &QPushButton::setEnabled);
        connect(doneButton_, &QPushButton::clicked, this, &RecoveryKeyDialog::finish);
    }

    codeStep_->hide();
    auto* steps = new QVBoxLayout(body_);
    steps->setContentsMargins(0, 0, 0, 0);
    steps->setSpacing(0);
    steps->addWidget(askStep_);
    steps->addWidget(codeStep_);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 22, 24, 20);
    layout->addWidget(body_);
    layout->addStretch(1);  // any extra height goes below the buttons, never between the lines
    master_->setFocus();
}

RecoveryKeyDialog::~RecoveryKeyDialog() { wipeCode(); }

void RecoveryKeyDialog::done(int result) {
    // Any way out but a successful Done (Cancel, Esc, ✕, locking) throws the made key away.
    if (made_ && !saved_ok_) {
        discard_();
        made_ = false;
    }
    if (!copyText_.isEmpty() && QGuiApplication::clipboard()->text() == copyText_) {
        QGuiApplication::clipboard()->clear();
    }
    VaultDialog::done(saved_ok_ ? QDialog::Accepted : result == QDialog::Accepted ? QDialog::Rejected : result);
}

void RecoveryKeyDialog::closeNow() {
    if (!copyText_.isEmpty() && QGuiApplication::clipboard()->text() == copyText_) {
        QGuiApplication::clipboard()->clear();
    }
    wipeCode();  // before the fade-out: nothing of the code stays on screen while locking
    reject();
}

void RecoveryKeyDialog::finish() {
    if (!saved_->isChecked()) {
        return;
    }
    saveProblem_->hide();
    const core::session::Status status = save_();
    if (!status.ok()) {
        saveProblem_->setText(QString(Text::tr("The recovery key wasn't saved (%1). Try Done again, or Cancel."))
                                  .arg(errorText(status)));
        saveProblem_->show();
        return;
    }
    saved_ok_ = true;
    accept();
}

void RecoveryKeyDialog::submit() {
    if (!createButton_->isEnabled()) {
        return;
    }
    std::string master = takeMasterPassword(master_);
    problem_->hide();
    createButton_->setEnabled(false);
    QApplication::setOverrideCursor(Qt::WaitCursor);
    repaint();  // the key derivations take about a second
    core::SecretBytes code;
    const core::session::Status status = make_(master, code);
    QApplication::restoreOverrideCursor();
    core::wipe_secret(master);
    if (status.ok()) {
        made_ = true;
        crossFade(body_);  // the password step fades into the code
        showCode(code);
        code.clear();
        askStep_->hide();
        codeStep_->show();
        layout()->activate();
        adjustSize();  // to the code step's own height (the labels wrap at the fixed width)
        saved_->setFocus();
        return;
    }
    problem_->setText(status.code() == core::session::ErrorCode::WrongPasswordOrDamaged
                          ? QString(Text::tr("That's not your master password. Nothing was changed."))
                          : QString(Text::tr("The recovery key wasn't made (%1).")).arg(errorText(status)));
    problem_->show();
    shakeWidget(master_);
    master_->setFocus();
}

void RecoveryKeyDialog::showCode(const core::SecretBytes& code) {
    const core::SecretBytes shown = core::recovery::format_code(code);
    // copyText_ owns the only QString copy of the one-line code once this returns, so wiping it
    // later (wipeCode) overwrites the real characters, not a shared copy.
    copyText_ = QString::fromLatin1(reinterpret_cast<const char*>(shown.data()), static_cast<qsizetype>(shown.size()));
    // On screen in two lines of four groups, big enough to copy by hand without mistakes: the
    // dash after the fourth group becomes the line break.
    QString twoLines = copyText_;
    const qsizetype breakAt =
        static_cast<qsizetype>(core::recovery::kGroupCount / 2 * (core::recovery::kGroupSize + 1)) - 1;
    twoLines[breakAt] = u'\n';  // detaches: twoLines gets its own buffer
    code_->setText(twoLines);
    wipeString(twoLines);
}

// --- RemoveRecoveryDialog ---

RemoveRecoveryDialog::RemoveRecoveryDialog(RemoveFn remove, QWidget* parent)
    : VaultDialog(parent), remove_(std::move(remove)) {
    setFixedWidth(440);
    auto* heading = text(Text::tr("Remove the recovery key?"), "dialogTitle", this);
    auto* intro = text(Text::tr("Its code stops working at once. After that, only your master password opens the vault: if "
                       "you forget it, nobody can open your vault, you included.\n"
                       "Type your master password to confirm."),
                       "subtitle", this);
    master_ = new QLineEdit(this);
    master_->setObjectName("passwordEdit");
    master_->setEchoMode(QLineEdit::Password);
    master_->setMaxLength(256);
    master_->setPlaceholderText(Text::tr("Your master password"));
    master_->addAction(icon("lock", QColor(palette::kTextMuted), 16), QLineEdit::LeadingPosition);
    spaceOutDots(master_);
    problem_ = text(QString(), "setupNote", this);
    problem_->setProperty("warning", true);
    problem_->hide();

    // Cancel is the default, so Enter in an empty box never removes anything by accident.
    auto* cancel = new QPushButton(Text::tr("Cancel"), this);
    cancel->setDefault(true);
    removeButton_ = new QPushButton(Text::tr("Remove"), this);
    removeButton_->setObjectName("dangerButton");
    removeButton_->setEnabled(false);
    auto* buttons = new QHBoxLayout;
    buttons->addStretch();
    buttons->addWidget(cancel);
    buttons->addWidget(removeButton_);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 22, 24, 20);
    layout->setSpacing(10);
    layout->addWidget(heading);
    layout->addWidget(intro);
    layout->addSpacing(6);
    layout->addWidget(master_);
    layout->addWidget(problem_);
    layout->addSpacing(8);
    layout->addLayout(buttons);
    layout->addStretch(1);

    connect(master_, &QLineEdit::textChanged, this,
            [this] { removeButton_->setEnabled(!master_->text().isEmpty()); });
    connect(master_, &QLineEdit::returnPressed, this, &RemoveRecoveryDialog::submit);
    connect(removeButton_, &QPushButton::clicked, this, &RemoveRecoveryDialog::submit);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    master_->setFocus();
}

void RemoveRecoveryDialog::submit() {
    if (!removeButton_->isEnabled()) {
        return;
    }
    std::string master = takeMasterPassword(master_);
    problem_->hide();
    removeButton_->setEnabled(false);
    QApplication::setOverrideCursor(Qt::WaitCursor);
    repaint();  // checking the password takes a moment (Argon2id)
    const core::session::Status status = remove_(master);
    QApplication::restoreOverrideCursor();
    core::wipe_secret(master);
    if (status.ok()) {
        accept();
        return;
    }
    problem_->setText(status.code() == core::session::ErrorCode::WrongPasswordOrDamaged
                          ? QString(Text::tr("That's not your master password. The recovery key was kept."))
                          : QString(Text::tr("The recovery key wasn't removed (%1)."))
                                .arg(errorText(status)));
    problem_->show();
    adjustSize();
    shakeWidget(master_);
    master_->setFocus();
}

// --- RecoveryKeyDialog (continued) ---

void RecoveryKeyDialog::wipeCode() {
    if (code_ != nullptr) {
        code_->clear();
    }
    wipeString(copyText_);
}

}  // namespace vault::ui
