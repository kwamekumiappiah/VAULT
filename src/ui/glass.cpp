#include "ui/glass.h"

#include <QEvent>
#include <QLinearGradient>
#include <QObject>
#include <QPainter>
#include <QPainterPath>
#include <QWidget>
#include <algorithm>
#include <cstring>

#include "ui/widgets/ambient_background.h"

namespace vault::ui {

namespace glass {

QColor tint(const char* paletteColour, double opacity) {
    QColor colour(paletteColour);
    colour.setAlphaF(opacity);
    return colour;
}

QColor swatch(const char* name) {
    for (const Swatch& entry : kAll) {
        if (std::strcmp(entry.name, name) == 0) {
            return tint(*entry.colour, entry.opacity);
        }
    }
    return Qt::transparent;
}

}  // namespace glass

void paintGlassPanel(QPainter& painter, const QRectF& rect, qreal radius, const QWidget* panel) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    const QRectF box = rect.adjusted(0.5, 0.5, -0.5, -0.5);
    QPainterPath shape;
    shape.addRoundedRect(box, radius, radius);

    // The body: the frosted background behind the panel, lightly tinted. (No background to
    // show: the older, plain see-through tint.)
    const bool frosted = panel != nullptr && AmbientBackground::paintBackdrop(painter, panel, shape);
    painter.fillPath(shape, glass::swatch(frosted ? "glass-frost" : "glass-panel"));

    // A sheen inside the top, and a slight shade inside the bottom: the glass is curved.
    const qreal sheenDepth = std::min<qreal>(box.height() / 3, 160);
    QLinearGradient sheen(box.topLeft(), QPointF(box.left(), box.top() + sheenDepth));
    sheen.setColorAt(0.0, glass::tint(palette::kTextOnAccent, 0.11));  // white light, in both themes
    sheen.setColorAt(1.0, Qt::transparent);
    painter.fillPath(shape, sheen);
    QLinearGradient shade(QPointF(box.left(), box.bottom() - std::min<qreal>(box.height() / 4, 120)), box.bottomLeft());
    shade.setColorAt(0.0, Qt::transparent);
    shade.setColorAt(1.0, glass::swatch("glass-shade"));
    painter.fillPath(shape, shade);

    painter.setBrush(Qt::NoBrush);
    // The outline: brightest at the top-left where the light hits, fading along the edges to a
    // quiet line, with a fainter cyan bounce at the bottom-right.
    QLinearGradient rim(box.topLeft(), box.bottomRight());
    rim.setColorAt(0.0, glass::swatch("glass-specular"));
    rim.setColorAt(0.18, glass::swatch("glass-rim"));
    rim.setColorAt(0.45, glass::swatch("glass-line"));
    rim.setColorAt(0.80, glass::swatch("glass-line"));
    rim.setColorAt(1.0, glass::swatch("glass-bounce"));
    painter.setPen(QPen(QBrush(rim), 1.2));
    painter.drawPath(shape);

    // A second, inner edge 1.5 px in: the glass's thickness catching the light.
    const QRectF inner = box.adjusted(1.5, 1.5, -1.5, -1.5);
    QLinearGradient thickness(inner.topLeft(), inner.bottomLeft());
    thickness.setColorAt(0.0, glass::swatch("glass-thickness"));
    thickness.setColorAt(0.5, Qt::transparent);
    thickness.setColorAt(1.0, glass::tint(palette::kGlowCyan, 0.05));
    painter.setPen(QPen(QBrush(thickness), 1.0));
    painter.drawRoundedRect(inner, radius - 1.5, radius - 1.5);

    // The highlight itself: a short bright arc along the top-left corner.
    QLinearGradient spark(box.topLeft(), QPointF(box.left() + std::min<qreal>(box.width() * 0.45, 260), box.top()));
    spark.setColorAt(0.0, glass::tint(palette::kGlowCyan, 0.95));  // neon blue
    spark.setColorAt(1.0, Qt::transparent);
    QPainterPath topLeft;
    topLeft.moveTo(box.left(), box.top() + radius * 2.2);
    topLeft.lineTo(box.left(), box.top() + radius);
    topLeft.arcTo(QRectF(box.left(), box.top(), radius * 2, radius * 2), 180, -90);
    topLeft.lineTo(box.left() + std::min<qreal>(box.width() * 0.45, 260), box.top());
    painter.setPen(QPen(QBrush(spark), 1.4, Qt::SolidLine, Qt::RoundCap));
    painter.drawPath(topLeft);
    painter.restore();
}

namespace {

// Paints a panel as glass in place of its stylesheet background (and stops the stylesheet's
// own painting); the panel's children still draw themselves on top.
class GlassPainter : public QObject {
public:
    GlassPainter(QWidget* panel, qreal radius) : QObject(panel), radius_(radius) {}

    bool eventFilter(QObject* watched, QEvent* event) override {
        if (event->type() == QEvent::Paint) {
            auto* panel = static_cast<QWidget*>(watched);
            QPainter painter(panel);
            paintGlassPanel(painter, panel->rect(), radius_, panel);
            return true;
        }
        return QObject::eventFilter(watched, event);
    }

private:
    qreal radius_;
};

}  // namespace

void makeGlass(QWidget* panel, qreal radius) {
    panel->setAttribute(Qt::WA_TranslucentBackground, false);
    panel->setAutoFillBackground(false);
    panel->installEventFilter(new GlassPainter(panel, radius));
}

}  // namespace vault::ui
