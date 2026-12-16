#include "ui/widgets/status_card.h"

#include <QColor>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QTime>
#include <QToolButton>
#include <QVBoxLayout>

#include "ui/icons.h"
#include "ui/palette.h"
#include "ui/widgets/row_layout.h"

namespace vault::ui {

StatusCard::StatusCard(QWidget* parent) : QFrame(parent) {
    setObjectName("statusCard");

    auto* badge = new QLabel(this);
    badge->setPixmap(iconPixmap("shield-check", QColor(palette::kColorCyan), 40));
    badge->setAlignment(Qt::AlignCenter);

    auto* title = new QLabel("Vault Unlocked", this);
    title->setObjectName("statusTitle");
    title->setAlignment(Qt::AlignCenter);

    note_ = new QLabel(this);
    note_->setObjectName("hint");
    note_->setAlignment(Qt::AlignCenter);

    // Lock Vault button: icon, text, and the shortcut on the right.
    auto* lockButton = new QPushButton(this);
    lockButton->setObjectName("lockButton");
    lockButton->setFixedHeight(40);
    lockButton->setCursor(Qt::PointingHandCursor);
    const RowParts row = buildRow(lockButton, "Lock Vault");
    row.icon->setPixmap(iconPixmap("lock", QColor(palette::kTextSecondary), 16));
    row.layout->setSpacing(8);
    auto* hint = new QLabel("Ctrl+L", lockButton);
    hint->setObjectName("shortcutHint");
    hint->setAttribute(Qt::WA_TransparentForMouseEvents);
    row.layout->addWidget(hint, 0, Qt::AlignVCenter);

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
    layout->addWidget(note_);
    layout->addSpacing(10);
    layout->addLayout(buttons);

    connect(lockButton, &QPushButton::clicked, this, &StatusCard::lockRequested);
    connect(powerButton, &QToolButton::clicked, this, &StatusCard::quitRequested);
}

void StatusCard::setUnlockedAt(const QTime& time) {
    note_->setText("Unlocked at " + QLocale::system().toString(time, QLocale::ShortFormat));
}

}  // namespace vault::ui
