#include "ui/widgets/status_card.h"
#include "ui/text.h"

#include <QColor>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QStyle>
#include <QTime>
#include <QToolButton>
#include <QVBoxLayout>

#include "ui/icons.h"
#include "ui/palette.h"
#include "ui/widgets/countdown_bar.h"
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

    auto* title = new QLabel(Text::tr("Vault Unlocked"), details_);
    title->setObjectName("statusTitle");
    title->setAlignment(Qt::AlignCenter);

    note_ = new QLabel(details_);
    note_->setObjectName("hint");
    note_->setAlignment(Qt::AlignCenter);

    bar_ = new CountdownBar(details_);
    // The bar is made a fixed 160 px wide (for the toast); here it spans the whole card.
    bar_->setMinimumWidth(0);
    bar_->setMaximumWidth(QWIDGETSIZE_MAX);
    bar_->setFixedHeight(6);
    bar_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    bar_->hide();  // only while auto-lock is on

    // Lock Vault button: icon, text, and the shortcut on the right.
    auto* lockButton = new QPushButton(this);
    lockButton->setObjectName("lockButton");
    lockButton->setFixedHeight(40);
    lockButton->setCursor(Qt::PointingHandCursor);
    const RowParts row = buildRow(lockButton, Text::tr("Lock Vault"));
    row.icon->setPixmap(iconPixmap("lock", QColor(palette::kTextSecondary), 16));
    row.layout->setSpacing(8);
    auto* hint = new QLabel(Text::tr("Ctrl+L"), lockButton);
    hint->setObjectName("shortcutHint");
    hint->setAttribute(Qt::WA_TransparentForMouseEvents);
    row.layout->addWidget(hint, 0, Qt::AlignVCenter);

    auto* powerButton = new QToolButton(this);
    powerButton->setObjectName("powerButton");
    powerButton->setIcon(icon("power", QColor(palette::kTextSecondary), 18));
    powerButton->setIconSize(QSize(18, 18));
    powerButton->setFixedSize(40, 40);
    powerButton->setToolTip(Text::tr("Lock and quit VAULT"));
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
    details->addSpacing(6);
    details->addWidget(bar_);
    details->addSpacing(8);

    layout_ = new QVBoxLayout(this);
    layout_->setContentsMargins(kFullMargins);
    layout_->setSpacing(4);
    layout_->addWidget(details_);
    layout_->addLayout(buttons);

    connect(lockButton, &QPushButton::clicked, this, &StatusCard::lockRequested);
    connect(powerButton, &QToolButton::clicked, this, &StatusCard::quitRequested);
}

void StatusCard::setUnlockedAt(const QTime& time) {
    unlockedText_ = Text::tr("Unlocked at ") + QLocale::system().toString(time, QLocale::ShortFormat);
    note_->setText(unlockedText_);
    note_->setToolTip(QString());
    setToolTip(compact_ ? note_->text() : QString());
}

void StatusCard::setAutoLock(bool enabled, int secondsLeft, double fractionLeft, bool warning) {
    if (!enabled) {
        bar_->hide();
        note_->setText(unlockedText_);
        note_->setToolTip(QString());
    } else {
        // Shown like a clock: "4:48", "0:09" ("%2" is padded to two digits with '0').
        note_->setText(QString("%1 %2:%3")
                           .arg(warning ? Text::tr("Locking in") : Text::tr("Auto-lock in"))
                           .arg(secondsLeft / 60)
                           .arg(secondsLeft % 60, 2, 10, QLatin1Char('0')));
        note_->setToolTip(unlockedText_);
        bar_->setFraction(fractionLeft);
        bar_->show();
    }
    if (warning != warning_) {
        warning_ = warning;
        bar_->setFillColor(QColor(warning ? palette::kWarning : palette::kColorPrimary));
        note_->setProperty("warning", warning);
        note_->style()->unpolish(note_);
        note_->style()->polish(note_);
    }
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
