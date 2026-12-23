#include "ui/dialogs/confirm_dialog.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

#include "ui/dialogs/dialog_frame.h"

namespace vault::ui {

ConfirmDialog::ConfirmDialog(const QString& title, const QString& message, const QString& confirmText,
                             QWidget* parent, const QString& cancelText, bool danger)
    : VaultDialog(parent) {
    setMaximumWidth(440);

    auto* heading = new QLabel(title, this);
    heading->setObjectName("dialogTitle");
    auto* text = new QLabel(message, this);
    text->setObjectName("subtitle");
    text->setWordWrap(true);

    auto* cancelButton = new QPushButton(cancelText, this);
    cancelButton->setDefault(true);  // Enter = Cancel: deleting always needs a deliberate click
    auto* confirmButton = new QPushButton(confirmText, this);
    confirmButton->setObjectName(danger ? "dangerButton" : "primaryButton");

    auto* buttons = new QHBoxLayout;
    buttons->addStretch();
    buttons->addWidget(cancelButton);
    buttons->addWidget(confirmButton);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 22, 24, 20);
    layout->setSpacing(10);
    layout->addWidget(heading);
    layout->addWidget(text);
    layout->addSpacing(12);
    layout->addLayout(buttons);

    connect(cancelButton, &QPushButton::clicked, this, &QDialog::reject);
    connect(confirmButton, &QPushButton::clicked, this, &QDialog::accept);
    cancelButton->setFocus();
}

}  // namespace vault::ui
