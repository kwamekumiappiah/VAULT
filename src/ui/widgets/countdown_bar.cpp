#include "ui/widgets/countdown_bar.h"

#include <QColor>
#include <QPainter>
#include <QRectF>
#include <algorithm>

#include "ui/palette.h"

namespace vault::ui {

namespace {
const QColor kTrackColor(palette::kBorderDefault);
const QColor kFillColor(palette::kColorPrimary);
}  // namespace

CountdownBar::CountdownBar(QWidget* parent) : QWidget(parent), fill_(kFillColor) {
    setFixedSize(sizeHint());
}

void CountdownBar::setFillColor(const QColor& colour) {
    fill_ = colour;
    update();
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
    painter.setBrush(fill_);
    painter.drawRoundedRect(fill, fillRadius, fillRadius);
}

}  // namespace vault::ui
