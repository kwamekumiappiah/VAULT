#pragma once

#include <QColor>
#include <QRectF>
#include <QString>

class QPainter;
class QPixmap;
class QWidget;

namespace vault::ui {

// Small drawing pieces shared by the entry list and the detail panel.

// The letter shown in an entry's monogram: the title's first letter or digit, upper case
// ("example mail" -> "E"); "?" if it has none.
QString monogramLetter(const QString& title);

// The monogram's colour: one of the palette's accents, always the same for the same title
// (picked by core::monogram_colour).
QColor monogramColour(const QString& title);

// A rounded square tinted in the title's colour, with its letter in the middle.
void paintMonogram(QPainter& painter, const QRectF& rect, const QString& title);

// The same monogram as a pixmap `side` px square (for a QLabel).
QPixmap monogramPixmap(const QString& title, int side, qreal devicePixelRatio);

// A five-pointed star in `rect`: filled when `filled`, otherwise just its outline. Drawn
// with rounded corners in the same weight as the Lucide icons.
void paintStar(QPainter& painter, const QRectF& rect, bool filled, const QColor& colour);

// A star as a pixmap `side` px square (for a button icon).
QPixmap starPixmap(bool filled, const QColor& colour, int side, qreal devicePixelRatio);

// Cross-fade: covers `widget` with a picture of how it looks now and fades that picture
// out, so whatever the widget shows next appears to fade in. Call it just before changing
// the widget's contents. `background` fills the picture behind see-through parts (the card
// colour). Does nothing when motion is off or the widget is hidden.
void crossFade(QWidget* widget, const QColor& background);

}  // namespace vault::ui
