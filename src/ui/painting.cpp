#include "ui/painting.h"

#include <QGraphicsOpacityEffect>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QVariantAnimation>
#include <QWidget>
#include <array>
#include <cmath>

#include "core/entry_list.h"
#include "ui/motion.h"
#include "ui/palette.h"
#include "ui/theme.h"

namespace vault::ui {

namespace {

// Accent colours monograms are picked from (palette accents that read well on navy).
constexpr std::array<const char*, 8> kMonogramColours = {
    palette::kColorPrimary, palette::kColorCyan, palette::kColorSky, palette::kColorBlue,
    palette::kSuccess,      palette::kWarning,   palette::kDanger,   palette::kFavorite,
};

}  // namespace

QString monogramLetter(const QString& title) {
    for (const QChar c : title) {
        if (c.isLetterOrNumber()) {
            return QString(c).toUpper();
        }
    }
    return QStringLiteral("?");
}

QColor monogramColour(const QString& title) {
    const std::size_t index = core::monogram_colour(title.toStdString(), kMonogramColours.size());
    return QColor(kMonogramColours[index]);
}

void paintMonogram(QPainter& painter, const QRectF& rect, const QString& title) {
    const QColor colour = monogramColour(title);
    QColor fill = colour;
    fill.setAlphaF(0.16F);
    QColor edge = colour;
    edge.setAlphaF(0.35F);
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(edge, 1.0));
    painter.setBrush(fill);
    const qreal radius = rect.width() * 0.26;
    painter.drawRoundedRect(rect.adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
    // The letter is sized from the square: about half its height.
    QFont font = uiFont(type::kItem);
    font.setPixelSize(qRound(rect.height() * 0.48));
    font.setWeight(QFont::Bold);
    painter.setFont(font);
    painter.setPen(colour);
    painter.drawText(rect, Qt::AlignCenter, monogramLetter(title));
    painter.restore();
}

QPixmap monogramPixmap(const QString& title, int side, qreal devicePixelRatio) {
    QPixmap pixmap(QSize(side, side) * devicePixelRatio);
    pixmap.setDevicePixelRatio(devicePixelRatio);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    paintMonogram(painter, QRectF(0, 0, side, side), title);
    return pixmap;
}

void paintStar(QPainter& painter, const QRectF& rect, bool filled, const QColor& colour) {
    // Five outer points and five inner points, alternating, starting at the top.
    const QPointF centre = rect.center();
    const qreal outer = std::min(rect.width(), rect.height()) * 0.46;
    const qreal inner = outer * 0.45;
    constexpr qreal kPi = 3.14159265358979;
    QPainterPath star;
    for (int i = 0; i < 10; ++i) {
        const qreal radius = (i % 2 == 0) ? outer : inner;
        const qreal angle = -kPi / 2 + i * kPi / 5;
        const QPointF point = centre + QPointF(std::cos(angle) * radius, std::sin(angle) * radius);
        if (i == 0) {
            star.moveTo(point);
        } else {
            star.lineTo(point);
        }
    }
    star.closeSubpath();
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    QPen pen(colour, std::max(1.2, rect.width() / 12.0));
    pen.setJoinStyle(Qt::RoundJoin);
    painter.setPen(pen);
    painter.setBrush(filled ? QBrush(colour) : Qt::NoBrush);
    painter.drawPath(star);
    painter.restore();
}

QPixmap starPixmap(bool filled, const QColor& colour, int side, qreal devicePixelRatio) {
    QPixmap pixmap(QSize(side, side) * devicePixelRatio);
    pixmap.setDevicePixelRatio(devicePixelRatio);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    paintStar(painter, QRectF(1, 1, side - 2, side - 2), filled, colour);
    return pixmap;
}

void crossFade(QWidget* widget, const QColor& background) {
    QWidget* host = widget->parentWidget();
    if (!motion::enabled() || host == nullptr || !widget->isVisible() || widget->size().isEmpty()) {
        return;
    }
    // A picture of the widget as it looks now, on the card's colour. (grab() would put Qt's
    // default window colour, which is light, behind see-through parts.)
    const qreal ratio = widget->devicePixelRatioF();
    QPixmap picture(widget->size() * ratio);
    picture.setDevicePixelRatio(ratio);
    picture.fill(background);
    widget->render(&picture, QPoint(), QRegion(), QWidget::DrawChildren);

    auto* cover = new QLabel(host);
    cover->setAttribute(Qt::WA_TransparentForMouseEvents);
    cover->setPixmap(picture);
    cover->setGeometry(widget->geometry());
    auto* fade = new QGraphicsOpacityEffect(cover);
    cover->setGraphicsEffect(fade);
    cover->show();
    cover->raise();

    auto* animation = new QVariantAnimation(cover);
    animation->setDuration(motion::kFast);
    animation->setEasingCurve(motion::easing());
    animation->setStartValue(1.0);
    animation->setEndValue(0.0);
    QObject::connect(animation, &QVariantAnimation::valueChanged, cover,
                     [fade](const QVariant& value) { fade->setOpacity(value.toReal()); });
    QObject::connect(animation, &QVariantAnimation::finished, cover, &QObject::deleteLater);
    animation->start();
}

}  // namespace vault::ui
