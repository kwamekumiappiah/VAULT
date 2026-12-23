#include "ui/widgets/toggle_switch.h"

#include <QColor>
#include <QPainter>
#include <QVariantAnimation>

#include "ui/motion.h"
#include "ui/palette.h"

namespace vault::ui {

ToggleSwitch::ToggleSwitch(QWidget* parent) : QAbstractButton(parent) {
    setCheckable(true);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::TabFocus);  // a click leaves no focus ring; Tab still reaches it
    setFixedSize(sizeHint());

    slide_ = new QVariantAnimation(this);
    slide_->setDuration(motion::kFast);
    slide_->setEasingCurve(motion::easing());
    connect(slide_, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        position_ = value.toReal();
        update();
    });
    connect(this, &QAbstractButton::toggled, this, [this](bool on) {
        slide_->stop();
        if (!motion::enabled()) {
            position_ = on ? 1.0 : 0.0;
            update();
            return;
        }
        slide_->setStartValue(position_);
        slide_->setEndValue(on ? 1.0 : 0.0);
        slide_->start();
    });
}

void ToggleSwitch::setCheckedNow(bool checked) {
    const QSignalBlocker block(this);
    setChecked(checked);
    slide_->stop();
    position_ = checked ? 1.0 : 0.0;
    update();
}

void ToggleSwitch::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF track = QRectF(rect()).adjusted(1, 1, -1, -1);
    const qreal radius = track.height() / 2;

    // The track blends from the off colour to blue as the knob slides.
    const QColor off(isEnabled() ? palette::kBgElevated : palette::kBgSecondary);
    const QColor on(isEnabled() ? palette::kColorPrimary : palette::kBgCard);
    QColor fill;
    fill.setRgbF(off.redF() + (on.redF() - off.redF()) * position_,
                 off.greenF() + (on.greenF() - off.greenF()) * position_,
                 off.blueF() + (on.blueF() - off.blueF()) * position_);
    const bool hot = isEnabled() && (underMouse() || hasFocus());
    p.setPen(QPen(QColor(hot ? palette::kColorSky : palette::kBorderDefault), 1));
    p.setBrush(fill);
    p.drawRoundedRect(track, radius, radius);

    const qreal knob = track.height() - 6;
    const qreal left = track.left() + 3;
    const qreal right = track.right() - 3 - knob;
    const QRectF knobRect(left + (right - left) * position_, track.top() + 3, knob, knob);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(isEnabled() ? palette::kTextOnAccent : palette::kTextDisabled));
    p.drawEllipse(knobRect);
}

void ToggleSwitch::enterEvent(QEnterEvent* event) {
    QAbstractButton::enterEvent(event);
    update();
}

void ToggleSwitch::leaveEvent(QEvent* event) {
    QAbstractButton::leaveEvent(event);
    update();
}

}  // namespace vault::ui
