#pragma once

#include <QColor>
#include <QRectF>

#include "ui/palette.h"

class QPainter;
class QWidget;

namespace vault::ui {

// The glass look (docs/design/palette.md, "Glass"): palette colours with transparency, so the
// window's ambient light shows through the panels.
namespace glass {

// A palette colour at the given opacity, 0..1.
QColor tint(const char* paletteColour, double opacity);

// Translucent fills by name, for the stylesheet (@glass-*) and for painting.
struct Swatch {
    const char* name;
    const char* colour;  // a palette colour (palette.h)
    double opacity;
};
inline constexpr Swatch kAll[] = {
    {"glass-panel", palette::kBgSecondary, 0.62},    // main panels: sidebar, list, detail, dashboard
    {"glass-inner", palette::kBgPanel, 0.50},        // cards inside a panel: rows, fields, header
    {"glass-raised", palette::kBgElevated, 0.55},    // controls on glass: search boxes, action bar
    {"glass-hover", palette::kBgElevated, 0.75},     // hovered rows and buttons
    {"glass-line", palette::kBorderDefault, 0.70},   // outlines on glass
    {"glass-rim", palette::kGlowCyan, 0.35},         // the top edge's highlight
    {"glass-sheen", palette::kTextPrimary, 0.045},   // the faint light inside the top of a panel
    {"glass-accent-top", palette::kColorPrimary, 0.30},   // chosen pill (tabs): blue glass, lighter at
    {"glass-accent-bottom", palette::kColorDeepBlue, 0.55}, //   the top and deeper at the bottom,
    {"glass-accent-line", palette::kColorPrimary, 0.65},  //   with a soft blue outline (like a chosen row)
};

// One of the swatches above, as a colour.
QColor swatch(const char* name);

}  // namespace glass

// Paints a glass panel: a see-through tinted fill, a faint sheen at the top, and an outline
// that is brightest along the top edge (light catching the rim).
void paintGlassPanel(QPainter& painter, const QRectF& rect, qreal radius);

// Makes `panel` draw itself as glass instead of its stylesheet background. Its children are
// drawn as usual, on top.
void makeGlass(QWidget* panel, qreal radius = 14);

}  // namespace vault::ui
