#include "ui/glass.h"

#include <QEvent>
#include <QLinearGradient>
#include <QObject>
#include <QPainter>
#include <QPainterPath>
#include <QWidget>
#include <cstring>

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
            return tint(entry.colour, entry.opacity);
        }
    }
    return Qt::transparent;
}

}  // namespace glass

void paintGlassPanel(QPainter& painter, const QRectF& rect, qreal radius) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    const QRectF box = rect.adjusted(0.5, 0.5, -0.5, -0.5);
    QPainterPath shape;
    shape.addRoundedRect(box, radius, radius);

    // The tinted, see-through body.
    painter.fillPath(shape, glass::swatch("glass-panel"));

    // A faint sheen inside the top, fading out a third of the way down.
    QLinearGradient sheen(box.topLeft(), QPointF(box.left(), box.top() + std::min<qreal>(box.height() / 3, 160)));
    sheen.setColorAt(0.0, glass::swatch("glass-sheen"));
    sheen.setColorAt(1.0, Qt::transparent);
    painter.fillPath(shape, sheen);

    // The rim: bright cyan-white along the top edge, settling into the normal outline.
    QLinearGradient rim(box.topLeft(), QPointF(box.left(), box.top() + std::min<qreal>(box.height(), 220)));
    rim.setColorAt(0.0, glass::swatch("glass-rim"));
    rim.setColorAt(0.35, glass::swatch("glass-line"));
    rim.setColorAt(1.0, glass::tint(palette::kBorderSubtle, 0.8));
    painter.setPen(QPen(QBrush(rim), 1.0));
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(shape);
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
            paintGlassPanel(painter, panel->rect(), radius_);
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
