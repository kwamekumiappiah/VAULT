#include "ui/dialogs/delete_item_dialog.h"
#include "ui/text.h"

#include <QFontMetrics>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QVariantAnimation>
#include <cmath>

#include "ui/palette.h"
#include "ui/widgets/countdown_bar.h"

namespace vault::ui {

namespace {

constexpr int kCountdownMs = 5000;  // the bar drains for 5 s: enough time to change your mind
constexpr int kFooterHeight = 40;   // both footer pages are this tall, so nothing jumps

QString quoted(const QString& text) {
    return QString::fromUtf8("“") + text + QString::fromUtf8("”");
}

}  // namespace

DeleteItemDialog::DeleteItemDialog(const QString& title, QWidget* parent)
    : DeleteItemDialog(QStringList{title}, parent) {}

DeleteItemDialog::DeleteItemDialog(const QStringList& titles, QWidget* parent) : VaultDialog(parent) {
    setFixedWidth(440);
    const bool many = titles.size() > 1;
    what_ = many ? QString(Text::tr("%1 credentials")).arg(titles.size()) : quoted(titles.value(0));

    auto* heading = new QLabel(QString(Text::tr("Delete %1?")).arg(what_), this);
    heading->setObjectName("dialogTitle");
    heading->setWordWrap(true);
    auto* message = new QLabel(many ? QString(Text::tr("They're removed from your vault, with their passwords, notes and tags. "
                                              "You can still undo it for a few seconds afterwards."))
                                    : QString(Text::tr("It's removed from your vault, with its password, notes and tags. "
                                              "You can still undo it for a few seconds afterwards.")),
                               this);
    message->setObjectName("subtitle");  // the same style as the other confirmations
    message->setWordWrap(true);
    QLabel* list = nullptr;
    if (many) {  // which ones: the first few, then how many more
        constexpr int kShown = 6;
        list = new QLabel(this);
        list->setObjectName("subtitle");
        list->setTextFormat(Qt::PlainText);
        ensurePolished();
        const QFontMetrics metrics(list->font());
        QStringList lines;
        for (int i = 0; i < titles.size() && i < kShown; ++i) {  // a long title ends in "…"
            lines << metrics.elidedText(QString::fromUtf8("•  ") + titles[i], Qt::ElideRight, 380);
        }
        if (titles.size() > kShown) {
            lines << QString(Text::tr("and %1 more")).arg(titles.size() - kShown);
        }
        list->setText(lines.join('\n'));
    }

    // --- Footer, page 0: Cancel / Delete ---
    cancelButton_ = new QPushButton(Text::tr("Cancel"), this);
    cancelButton_->setDefault(true);  // Enter = Cancel: deleting always needs a deliberate click
    deleteButton_ = new QPushButton(Text::tr("Delete"), this);
    deleteButton_->setObjectName("dangerButton");
    deleteButton_->setAutoDefault(false);
    auto* choosePage = new QWidget(this);
    auto* chooseRow = new QHBoxLayout(choosePage);
    chooseRow->setContentsMargins(0, 0, 0, 0);
    chooseRow->addStretch();
    chooseRow->addWidget(cancelButton_);
    chooseRow->addWidget(deleteButton_);

    // --- Footer, page 1: the draining bar ---
    countdownText_ = new QLabel(this);
    countdownText_->setObjectName("countdownText");
    bar_ = new CountdownBar(this);
    bar_->setFillColor(QColor(palette::kDanger));
    bar_->setMinimumWidth(0);
    bar_->setMaximumWidth(QWIDGETSIZE_MAX);
    stopButton_ = new QPushButton(Text::tr("Cancel"), this);
    stopButton_->setAutoDefault(false);
    auto* countPage = new QWidget(this);
    auto* countText = new QVBoxLayout;
    countText->setSpacing(6);
    countText->addWidget(countdownText_);
    countText->addWidget(bar_);
    auto* countRow = new QHBoxLayout(countPage);
    countRow->setContentsMargins(0, 0, 0, 0);
    countRow->setSpacing(14);
    countRow->addLayout(countText, 1);
    countRow->addWidget(stopButton_);

    footer_ = new QStackedWidget(this);
    footer_->setFixedHeight(kFooterHeight);
    footer_->addWidget(choosePage);
    footer_->addWidget(countPage);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 22, 24, 20);
    layout->setSpacing(10);
    layout->addWidget(heading);
    layout->addWidget(message);
    if (list != nullptr) {
        layout->addWidget(list);
    }
    layout->addSpacing(10);
    layout->addWidget(footer_);

    // The countdown: the bar drains from full to empty; the text counts the seconds down.
    countdown_ = new QVariantAnimation(this);
    countdown_->setStartValue(1.0);
    countdown_->setEndValue(0.0);  // linear: every second takes the same width
    countdown_->setDuration(kCountdownMs);
    connect(countdown_, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        const qreal left = value.toReal();
        bar_->setFraction(left);
        const int seconds = static_cast<int>(std::ceil(left * kCountdownMs / 1000.0));
        countdownText_->setText(QString(Text::tr("Deleting %1 in %2 s…")).arg(what_).arg(seconds));
    });
    connect(countdown_, &QVariantAnimation::finished, this, [this] {
        counting_ = false;
        accept();  // the bar ran out: now it really happens
    });

    connect(cancelButton_, &QPushButton::clicked, this, &QDialog::reject);
    connect(deleteButton_, &QPushButton::clicked, this, &DeleteItemDialog::startCountdown);
    connect(stopButton_, &QPushButton::clicked, this, &DeleteItemDialog::stopCountdown);
    cancelButton_->setFocus();
}

void DeleteItemDialog::startCountdown() {
    if (counting_) {
        return;
    }
    counting_ = true;
    footer_->setCurrentIndex(1);
    stopButton_->setDefault(true);  // now Enter stops it too
    stopButton_->setFocus();
    countdown_->start();
}

void DeleteItemDialog::stopCountdown() {
    if (!counting_) {
        return;
    }
    counting_ = false;
    countdown_->stop();
    bar_->setFraction(1.0);
    stopButton_->setDefault(false);
    footer_->setCurrentIndex(0);
    cancelButton_->setDefault(true);
    deleteButton_->setFocus();
}

void DeleteItemDialog::reject() {
    if (counting_) {
        stopCountdown();  // Esc or ✕ while the bar drains: stop, and stay open
        return;
    }
    VaultDialog::reject();
}

void DeleteItemDialog::done(int result) {
    if (counting_ && result != Accepted) {
        stopCountdown();
        return;
    }
    VaultDialog::done(result);
}

}  // namespace vault::ui
