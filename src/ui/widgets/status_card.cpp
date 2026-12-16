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

namespace {
const QMargins kFullMargins(14, 16, 14, 14);
const QMargins kCompactMargins(10, 10, 10, 10);
}  // namespace

StatusCard::StatusCard(QWidget* parent) : QFrame(parent) {
    setObjectName("statusCard");

    details_ = new QWidget(this);
    auto* badge = new QLabel(details_);
    badge->setPixmap(iconPixmap("shield-check", QColor(palette::kColorCyan), 40));
    badge->setAlignment(Qt::AlignCenter);

    auto* title = new QLabel("Vault Unlocked", details_);
    title->setObjectName("statusTitle");
    title->setAlignment(Qt::AlignCenter);

    note_ = new QLabel(details_);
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

    auto* details = new QVBoxLayout(details_);
    details->setContentsMargins(0, 0, 0, 0);
    details->setSpacing(4);
    details->addWidget(badge);
    details->addSpacing(4);
    details->addWidget(title);
    details->addWidget(note_);
    details->addSpacing(10);

    layout_ = new QVBoxLayout(this);
    layout_->setContentsMargins(kFullMargins);
    layout_->setSpacing(4);
    layout_->addWidget(details_);
    layout_->addLayout(buttons);

    connect(lockButton, &QPushButton::clicked, this, &StatusCard::lockRequested);
    connect(powerButton, &QToolButton::clicked, this, &StatusCard::quitRequested);
}

void StatusCard::setUnlockedAt(const QTime& time) {
    note_->setText("Unlocked at " + QLocale::system().toString(time, QLocale::ShortFormat));
    setToolTip(compact_ ? note_->text() : QString());
}

void StatusCard::setCompact(bool compact) {
    if (compact == compact_) {
        return;
    }
    compact_ = compact;
    details_->setVisible(!compact);
    layout_->setContentsMargins(compact ? kCompactMargins : kFullMargins);
    setToolTip(compact ? note_->text() : QString());
}

int StatusCard::compactSaving() const {
    return details_->sizeHint().height() + layout_->spacing()
           + (kFullMargins.top() + kFullMargins.bottom())
           - (kCompactMargins.top() + kCompactMargins.bottom());
}

}  // namespace vault::ui
