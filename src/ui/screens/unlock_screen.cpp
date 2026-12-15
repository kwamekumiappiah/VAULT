#include "ui/screens/unlock_screen.h"

#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace vault::ui {

UnlockScreen::UnlockScreen(QWidget* parent) : QWidget(parent) {
    auto* form = new QWidget(this);
    form->setFixedWidth(360);

    auto* title = new QLabel("VAULT", form);
    title->setObjectName("screenTitle");
    title->setAlignment(Qt::AlignCenter);

    auto* subtitle = new QLabel("Enter your master password", form);
    subtitle->setObjectName("hint");
    subtitle->setAlignment(Qt::AlignCenter);

    passwordEdit_ = new QLineEdit(form);
    passwordEdit_->setEchoMode(QLineEdit::Password);
    passwordEdit_->setPlaceholderText("Master password");

    unlockButton_ = new QPushButton("Unlock", form);
    unlockButton_->setObjectName("primaryButton");
    unlockButton_->setEnabled(false);

    auto* notice = new QLabel("Temporary placeholder: no password is checked yet.", form);
    notice->setObjectName("hint");
    notice->setAlignment(Qt::AlignCenter);

    auto* column = new QVBoxLayout(form);
    column->setSpacing(12);
    column->addWidget(title);
    column->addWidget(subtitle);
    column->addSpacing(8);
    column->addWidget(passwordEdit_);
    column->addWidget(unlockButton_);
    column->addWidget(notice);

    auto* outer = new QVBoxLayout(this);
    outer->addStretch();
    outer->addWidget(form, 0, Qt::AlignHCenter);
    outer->addStretch();

    // The button is only clickable when the field isn't empty.
    connect(passwordEdit_, &QLineEdit::textChanged, this,
            [this](const QString& text) { unlockButton_->setEnabled(!text.isEmpty()); });
    connect(unlockButton_, &QPushButton::clicked, this, &UnlockScreen::onUnlockClicked);
    connect(passwordEdit_, &QLineEdit::returnPressed, this, &UnlockScreen::onUnlockClicked);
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
