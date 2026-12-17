#include "ui/widgets/toast.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QPropertyAnimation>
#include <QPushButton>
#include <algorithm>

#include "ui/widgets/countdown_bar.h"

namespace vault::ui {

namespace {
constexpr int kMaxWidth = 460;     // the pill's widest size
constexpr int kBottomMargin = 16;  // gap between the pill and the window's bottom edge
constexpr int kSideMargin = 16;    // keeps the pill inside narrow windows
}  // namespace

Toast::Toast(QWidget* parent) : QFrame(parent) {
    setObjectName("toast");
    setAttribute(Qt::WA_TransparentForMouseEvents);  // clicks go to whatever is underneath

    label_ = new QLabel(this);
    bar_ = new CountdownBar(this);
    action_ = new QPushButton(this);
    action_->setObjectName("toastAction");
    action_->setCursor(Qt::PointingHandCursor);
    action_->hide();
    connect(action_, &QPushButton::clicked, this, [this] {
        dismiss();
        emit actionTriggered();
    });

    // Animates the bar's "fraction" property from its start value to empty at a constant speed.
    barAnimation_ = new QPropertyAnimation(bar_, "fraction", this);
    barAnimation_->setEasingCurve(QEasingCurve::Linear);

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(16, 10, 16, 10);
    layout->addWidget(label_, 1);
    layout->addWidget(bar_);
    layout->addWidget(action_);

    hideTimer_.setSingleShot(true);
    connect(&hideTimer_, &QTimer::timeout, this, &Toast::dismiss);

    if (parent != nullptr) {
        parent->installEventFilter(this);
    }
    hide();
}

void Toast::showMessage(const QString& text, int durationMs) {
    setActionMode(false);
    label_->setAlignment(Qt::AlignCenter);  // a plain message sits in the middle of the pill
    label_->setText(text);
    barAnimation_->stop();
    bar_->hide();
    hideTimer_.start(durationMs);
    showFloating();
}

void Toast::startCountdown(int remainingMs, int totalMs) {
    setActionMode(false);
    hideTimer_.stop();  // stays visible until the guard says cleared or cancelled
    barAnimation_->stop();
    if (totalMs > 0 && remainingMs > 0) {
        barAnimation_->setStartValue(qreal(remainingMs) / totalMs);
        barAnimation_->setEndValue(qreal(0));
        barAnimation_->setDuration(remainingMs);  // ends exactly at the guard's deadline
        barAnimation_->start();
    }
    label_->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);  // text on the left, bar on the right
    bar_->show();
    showFloating();
}

void Toast::setCountdownText(const QString& text) {
    label_->setText(text);
}

void Toast::showAction(const QString& text, const QString& actionText, int durationMs) {
    setActionMode(true);
    action_->setText(actionText);
    label_->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    label_->setText(text);
    barAnimation_->stop();
    barAnimation_->setStartValue(qreal(1));
    barAnimation_->setEndValue(qreal(0));
    barAnimation_->setDuration(durationMs);  // shows how long the offer lasts
    barAnimation_->start();
    bar_->show();
    hideTimer_.start(durationMs);
    showFloating();
}

void Toast::dismiss() {
    hideTimer_.stop();
    barAnimation_->stop();
    label_->clear();
    setActionMode(false);
    hide();
}

void Toast::dismissAction() {
    if (action_->isVisible()) {
        dismiss();
    }
}

void Toast::setActionMode(bool on) {
    action_->setVisible(on);
    setAttribute(Qt::WA_TransparentForMouseEvents, !on);  // only an action needs clicks
}

bool Toast::eventFilter(QObject* watched, QEvent* event) {
    if (watched == parentWidget() && event->type() == QEvent::Resize && isVisible()) {
        reposition();
    }
    return QFrame::eventFilter(watched, event);  // never swallow the parent's events
}

void Toast::showFloating() {
    reposition();
    raise();  // draw above the screens
    show();
}

void Toast::reposition() {
    const QWidget* area = parentWidget();
    if (area == nullptr) {
        return;
    }
    const int width = std::min(kMaxWidth, area->width() - 2 * kSideMargin);
    const int height = sizeHint().height();
    setGeometry((area->width() - width) / 2, area->height() - height - kBottomMargin, width, height);
}

}  // namespace vault::ui
