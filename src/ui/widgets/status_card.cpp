#include "ui/widgets/status_card.h"

#include <QColor>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>

#include "ui/icons.h"
#include "ui/palette.h"

namespace vault::ui {

StatusCard::StatusCard(QWidget* parent) : QFrame(parent) {
    setObjectName("statusCard");

    auto* badge = new QLabel(this);
    badge->setPixmap(iconPixmap("shield-check", QColor(palette::kColorCyan), 40));
    badge->setAlignment(Qt::AlignCenter);

    auto* title = new QLabel("Vault Unlocked", this);
    title->setObjectName("statusTitle");
    title->setAlignment(Qt::AlignCenter);

    // No fake timer: auto-lock is built in M12.
    auto* note = new QLabel("Auto-lock arrives in M12", this);
    note->setObjectName("hint");
    note->setAlignment(Qt::AlignCenter);

    // Lock Vault button: icon, text, and the shortcut on the right.
    auto* lockButton = new QPushButton(this);
    lockButton->setObjectName("lockButton");
    lockButton->setFixedHeight(40);
    lockButton->setCursor(Qt::PointingHandCursor);
    auto* lockIcon = new QLabel(lockButton);
    lockIcon->setPixmap(iconPixmap("lock", QColor(palette::kTextSecondary), 16));
    auto* lockText = new QLabel("Lock Vault", lockButton);
    auto* lockHint = new QLabel("Ctrl+L", lockButton);
    lockHint->setObjectName("shortcutHint");
    for (QLabel* label : {lockIcon, lockText, lockHint}) {
        label->setAttribute(Qt::WA_TransparentForMouseEvents);  // clicks go to the button
    }
    auto* lockLayout = new QHBoxLayout(lockButton);
    lockLayout->setContentsMargins(12, 0, 12, 0);
    lockLayout->setSpacing(8);
    lockLayout->addWidget(lockIcon);
    lockLayout->addWidget(lockText);
    lockLayout->addStretch();
    lockLayout->addWidget(lockHint);

    auto* powerButton = new QToolButton(this);
    powerButton->setObjectName("powerButton");
    powerButton->setIcon(icon("power", QColor(palette::kTextSecondary), 18));
    powerButton->setIconSize(QSize(18, 18));
    powerButton->setFixedSize(40, 40);
    powerButton->setToolTip("Lock and quit VAULT");
    powerButton->setCursor(Qt::PointingHandCursor);

    auto* buttons = new QHBoxLayout;
    buttons->setSpacing(8);
    buttons->addWidget(lockButton, 1);
    buttons->addWidget(powerButton);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(14, 16, 14, 14);
    layout->setSpacing(4);
    layout->addWidget(badge);
    layout->addSpacing(4);
    layout->addWidget(title);
    layout->addWidget(note);
    layout->addSpacing(10);
    layout->addLayout(buttons);

    connect(lockButton, &QPushButton::clicked, this, &StatusCard::lockRequested);
    connect(powerButton, &QToolButton::clicked, this, &StatusCard::quitRequested);
}

}  // namespace vault::ui
