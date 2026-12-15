#include "ui/widgets/countdown_bar.h"

#include <QColor>
#include <QPainter>
#include <QRectF>
#include <algorithm>

namespace vault::ui {

namespace {
// Same colours as the dark theme. They move into the theme when light/dark arrives (M17).
const QColor kTrackColor("#3c3f45");
const QColor kFillColor("#4f8cff");
}  // namespace

CountdownBar::CountdownBar(QWidget* parent) : QWidget(parent) {
    setFixedSize(sizeHint());
}

void CountdownBar::setFraction(qreal fraction) {
    fraction_ = std::clamp(fraction, qreal(0), qreal(1));
    update();  // ask Qt to repaint soon
}

void CountdownBar::paintEvent(QPaintEvent* /*event*/) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);  // smooth edges and sub-pixel widths
    painter.setPen(Qt::NoPen);

    // The grey track: a full-width pill.
    const QRectF track(rect());
    const qreal radius = track.height() / 2;
    painter.setBrush(kTrackColor);
    painter.drawRoundedRect(track, radius, radius);

    // The blue fill: a pill as wide as the time left. Its corner radius never exceeds
    // half its width, so a tiny remainder is still a small rounded shape, not a square.
    const qreal fillWidth = track.width() * fraction_;
    if (fillWidth <= 0.0) {
        return;
    }
    const QRectF fill(track.left(), track.top(), fillWidth, track.height());
    const qreal fillRadius = std::min(radius, fillWidth / 2);
    painter.setBrush(kFillColor);
    painter.drawRoundedRect(fill, fillRadius, fillRadius);
}

}  // namespace vault::ui
