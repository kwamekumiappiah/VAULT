#pragma once

#include <QColor>
#include <QMargins>
#include <QRectF>
#include <QString>

class QPainter;
class QScrollArea;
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

// An item's picture (W2): its website's icon, on its own and fitted to the square, when VAULT has one (the
// "Show website icons" setting, SiteIconService), otherwise its monogram. A newly downloaded
// icon fades in over the monogram.
void paintEntryIcon(QPainter& painter, const QRectF& rect, const QString& title, const QString& website);
QPixmap entryIconPixmap(const QString& title, const QString& website, int side, qreal devicePixelRatio);
// A five-pointed star in `rect`: filled when `filled`, otherwise just its outline. Drawn
// with rounded corners in the same weight as the Lucide icons.
void paintStar(QPainter& painter, const QRectF& rect, bool filled, const QColor& colour);

// A star as a pixmap `side` px square (for a button icon).
QPixmap starPixmap(bool filled, const QColor& colour, int side, qreal devicePixelRatio);

// Rounds what a scroll area shows: its contents are drawn only inside a rounded rectangle
// (the visible area minus `inset`, corners of `radius`), so a card cut off at the top or
// bottom edge still has rounded corners instead of pointed ones. Like the entry list's rows.
void roundScrollCorners(QScrollArea* area, const QMargins& inset, qreal radius);

// Cross-fade: covers `widget` with a picture of how it looks now and fades that picture
// out, so whatever the widget shows next appears to fade in. Call it just before changing
// the widget's contents. The picture is what is on screen there, glass and light included.
// Does nothing when motion is off or the widget is hidden.
void crossFade(QWidget* widget);

}  // namespace vault::ui
