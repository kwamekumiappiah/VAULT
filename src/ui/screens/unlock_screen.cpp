#include "ui/screens/unlock_screen.h"
#include "ui/text.h"

#include <QComboBox>
#include <algorithm>

#include <QColor>
#include <QEvent>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>

#include "ui/caps_lock.h"
#include "ui/glass.h"
#include "ui/language.h"
#include "ui/icons.h"
#include "ui/master_input.h"
#include "ui/palette.h"
#include "ui/theme.h"

namespace vault::ui {

UnlockScreen::UnlockScreen(QWidget* parent) : QWidget(parent) {
    auto* card = new QFrame(this);
    card_ = card;
    card->setObjectName("card");
    card->setFixedWidth(400);
    makeGlass(card);

    auto* logo = new QLabel(card);
    logo->setPixmap(iconPixmap("shield", QColor(palette::kColorCyan), 64));
    logo->setAlignment(Qt::AlignCenter);

    auto* wordmark = new QLabel("VAULT", card);
    wordmark->setFont(wordmarkFont(32));
    wordmark->setAlignment(Qt::AlignCenter);

    auto* tagline = new QLabel(Text::tr("Password Manager"), card);
    tagline->setObjectName("subtitle");
    tagline->setAlignment(Qt::AlignCenter);

    auto* prompt = new QLabel(Text::tr("Enter your master password"), card);
    prompt->setObjectName("hint");
    prompt->setAlignment(Qt::AlignCenter);

    passwordEdit_ = new QLineEdit(card);
    passwordEdit_->setEchoMode(QLineEdit::Password);
    passwordEdit_->setPlaceholderText(Text::tr("Master password"));
    spaceOutDots(passwordEdit_);  // room between the dots, like Setup and the editor
    passwordEdit_->addAction(icon("lock", QColor(palette::kTextMuted), 16), QLineEdit::LeadingPosition);

    capsNote_ = new QLabel(Text::tr("Caps Lock is on."), card);
    capsNote_->setObjectName("setupNote");
    capsNote_->setProperty("warning", true);
    capsNote_->hide();
    passwordEdit_->installEventFilter(this);

    message_ = new QLabel(card);
    message_->setObjectName("setupNote");
    message_->setWordWrap(true);
    message_->setAlignment(Qt::AlignCenter);
    message_->hide();

    unlockButton_ = new QPushButton(Text::tr("Unlock"), card);
    unlockButton_->setObjectName("primaryButton");
    unlockButton_->setCursor(Qt::PointingHandCursor);
    unlockButton_->setEnabled(false);

    // R6: only offered when the vault has a recovery key (setRecoveryAvailable).
    forgotButton_ = new QPushButton(Text::tr("Forgot master password?"), card);
    forgotButton_->setObjectName("securityLink");
    forgotButton_->setCursor(Qt::PointingHandCursor);
    forgotButton_->hide();

    auto* notice = new QLabel(Text::tr("Your vault is encrypted on this PC."), card);
    notice->setObjectName("hint");
    notice->setAlignment(Qt::AlignCenter);
    notice->setWordWrap(true);

    auto* column = new QVBoxLayout(card);
    column->setContentsMargins(36, 36, 36, 32);
    column->setSpacing(10);
    column->addWidget(logo);
    column->addSpacing(6);
    column->addWidget(wordmark);
    column->addWidget(tagline);
    column->addSpacing(20);
    column->addWidget(prompt);
    column->addWidget(passwordEdit_);
    column->addWidget(capsNote_);
    column->addWidget(message_);
    column->addWidget(unlockButton_);
    column->addWidget(forgotButton_, 0, Qt::AlignHCenter);
    // B1: the vault won't open (forgotten password, a damaged file): start again from a backup.
    auto* restore = new QPushButton(Text::tr("Restore from a backup"), card);
    restore->setObjectName("securityLink");
    restore->setCursor(Qt::PointingHandCursor);
    restore->setToolTip(Text::tr("Replaces this vault with a backup. The vault here is kept next to it as a safety copy."));
    column->addWidget(restore, 0, Qt::AlignHCenter);
    connect(restore, &QPushButton::clicked, this, [this] {
        if (!busy_) {
            emit restoreRequested();
        }
    });
    column->addSpacing(6);
    column->addWidget(notice);
    // L3: the language, also when the vault is locked (Settings has the same list).
    language_ = makeLanguagePicker(card);
    column->addSpacing(4);
    column->addWidget(language_, 0, Qt::AlignHCenter);
    connect(language_, &QComboBox::activated, this, [this] {
        if (!busy_) {
            emit languageChosen(language_->currentData().toString());
        }
    });

    auto* outer = new QVBoxLayout(this);
    outer->addStretch();
    outer->addWidget(card, 0, Qt::AlignHCenter);
    outer->addStretch();

    waitTimer_ = new QTimer(this);
    waitTimer_->setInterval(1000);
    connect(waitTimer_, &QTimer::timeout, this, &UnlockScreen::tick);

    connect(passwordEdit_, &QLineEdit::textChanged, this, [this] { updateButton(); });
    connect(unlockButton_, &QPushButton::clicked, this, &UnlockScreen::onUnlockClicked);
    connect(passwordEdit_, &QLineEdit::returnPressed, this, &UnlockScreen::onUnlockClicked);
    connect(forgotButton_, &QPushButton::clicked, this, [this] {
        if (!busy_) {
            emit forgotPasswordRequested();
        }
    });
}

void UnlockScreen::setRecoveryAvailable(bool available) { forgotButton_->setVisible(available); }

bool UnlockScreen::eventFilter(QObject* watched, QEvent* event) {
    if (watched == passwordEdit_) {
        const QEvent::Type type = event->type();
        if (type == QEvent::KeyPress || type == QEvent::KeyRelease || type == QEvent::FocusIn ||
            type == QEvent::FocusOut) {
            capsNote_->setVisible(passwordEdit_->hasFocus() && capsLockOn());
        }
    }
    return QWidget::eventFilter(watched, event);
}

void UnlockScreen::reset() {
    passwordEdit_->clear();
    message_->hide();
    setBusy(false);
    passwordEdit_->setFocus();
}

void UnlockScreen::setMessage(const QString& text) {
    message_->setProperty("warning", false);
    message_->style()->unpolish(message_);
    message_->style()->polish(message_);
    message_->setText(text);
    message_->setVisible(!text.isEmpty());
}

std::string UnlockScreen::takePassword() {
    return takeMasterPassword(passwordEdit_);
}

void UnlockScreen::setLanguage(const QString& code) {
    language_->setCurrentIndex(std::max(0, language_->findData(code)));
}

void UnlockScreen::setBusy(bool busy) {
    busy_ = busy;
    passwordEdit_->setEnabled(!busy);
    language_->setEnabled(!busy);
    if (busy) {
        message_->hide();
    } else {
        passwordEdit_->setFocus();
    }
    updateButton();
}

void UnlockScreen::showWrongPassword(int waitSeconds) {
    setBusy(false);
    showProblem(Text::tr("That's not the master password."));
    shakeWidget(card_);
    waitLeft_ = waitSeconds;
    if (waitLeft_ > 0) {
        waitTimer_->start();
    }
    updateButton();
}

void UnlockScreen::showProblem(const QString& text) {
    setBusy(false);
    message_->setProperty("warning", true);  // amber, like the Caps Lock note
    message_->style()->unpolish(message_);
    message_->style()->polish(message_);
    message_->setText(text);
    message_->show();
}

void UnlockScreen::tick() {
    if (--waitLeft_ <= 0) {
        waitLeft_ = 0;
        waitTimer_->stop();
    }
    updateButton();
}

void UnlockScreen::updateButton() {
    if (busy_) {
        unlockButton_->setText(Text::tr("Unlocking…"));
        unlockButton_->setEnabled(false);
    } else if (waitLeft_ > 0) {
        unlockButton_->setText(QString(Text::tr("Try again in %1 s")).arg(waitLeft_));
        unlockButton_->setEnabled(false);
    } else {
        unlockButton_->setText(Text::tr("Unlock"));
        unlockButton_->setEnabled(!passwordEdit_->text().isEmpty());
    }
}

void UnlockScreen::onUnlockClicked() {
    if (!unlockButton_->isEnabled()) {
        return;
    }
    emit unlockRequested();
}

}  // namespace vault::ui
