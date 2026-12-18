#include "ui/screens/unlock_screen.h"

#include <QColor>
#include <QEvent>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

#include "ui/caps_lock.h"
#include "ui/glass.h"
#include "ui/icons.h"
#include "ui/palette.h"
#include "ui/theme.h"

namespace vault::ui {

UnlockScreen::UnlockScreen(QWidget* parent) : QWidget(parent) {
    auto* card = new QFrame(this);
    card->setObjectName("card");
    card->setFixedWidth(400);
    makeGlass(card);

    auto* logo = new QLabel(card);
    logo->setPixmap(iconPixmap("shield", QColor(palette::kColorCyan), 64));
    logo->setAlignment(Qt::AlignCenter);

    auto* wordmark = new QLabel("VAULT", card);
    wordmark->setFont(wordmarkFont(32));
    wordmark->setAlignment(Qt::AlignCenter);

    auto* tagline = new QLabel("Password Manager", card);
    tagline->setObjectName("subtitle");
    tagline->setAlignment(Qt::AlignCenter);

    auto* prompt = new QLabel("Enter your master password", card);
    prompt->setObjectName("hint");
    prompt->setAlignment(Qt::AlignCenter);

    passwordEdit_ = new QLineEdit(card);
    passwordEdit_->setEchoMode(QLineEdit::Password);
    passwordEdit_->setPlaceholderText("Master password");
    passwordEdit_->addAction(icon("lock", QColor(palette::kTextMuted), 16), QLineEdit::LeadingPosition);

    capsNote_ = new QLabel("Caps Lock is on.", card);
    capsNote_->setObjectName("setupNote");
    capsNote_->setProperty("warning", true);
    capsNote_->hide();
    passwordEdit_->installEventFilter(this);

    unlockButton_ = new QPushButton("Unlock", card);
    unlockButton_->setObjectName("primaryButton");
    unlockButton_->setEnabled(false);

    auto* notice = new QLabel("Temporary placeholder: no password is checked yet.", card);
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
    column->addWidget(unlockButton_);
    column->addSpacing(6);
    column->addWidget(notice);

    auto* outer = new QVBoxLayout(this);
    outer->addStretch();
    outer->addWidget(card, 0, Qt::AlignHCenter);
    outer->addStretch();

    // The button is only clickable when the field isn't empty.
    connect(passwordEdit_, &QLineEdit::textChanged, this,
            [this](const QString& text) { unlockButton_->setEnabled(!text.isEmpty()); });
    connect(unlockButton_, &QPushButton::clicked, this, &UnlockScreen::onUnlockClicked);
    connect(passwordEdit_, &QLineEdit::returnPressed, this, &UnlockScreen::onUnlockClicked);
}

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
    passwordEdit_->setFocus();
}

// TEMPORARY: placeholder unlock, no authentication. Removed in M16.
// Only checks that the field isn't empty. The typed text is never copied into a
// variable, stored, logged or printed.
void UnlockScreen::onUnlockClicked() {
    if (passwordEdit_->text().isEmpty()) {
        return;
    }
    passwordEdit_->clear();
    emit unlockRequested();
}

}  // namespace vault::ui
