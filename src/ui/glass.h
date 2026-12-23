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
    const char* const* colour;  // a palette colour's name (palette.h): its current colour
    double opacity;
};
inline const Swatch kAll[] = {
    {"glass-panel", &palette::kBgSecondary, 0.62},    // main panels: sidebar, list, detail, dashboard
    {"glass-inner", &palette::kBgPanel, 0.50},        // cards inside a panel: rows, fields, header
    {"glass-raised", &palette::kBgElevated, 0.55},    // controls on glass: search boxes, action bar
    {"glass-hover", &palette::kBgElevated, 0.75},     // hovered rows and buttons
    {"glass-solid", &palette::kBgPanel, 0.85},        // controls over the banner (the top search box): easy to see
    {"glass-line", &palette::kBorderDefault, 0.70},   // outlines on glass
    {"glass-rim", &palette::kGlowCyan, 0.35},         // the top edge's highlight
    {"glass-sheen", &palette::kTextOnAccent, 0.045}, // the faint (white) light inside the top of a panel
    // Liquid glass (main panels over the frosted background):
    {"glass-frost", &palette::kBgSecondary, 0.30},     //   the body's tint over the frosted backdrop
    {"glass-scatter", &palette::kGlowBlue, 0.16},      //   light scattered inside the frost (screen blend)
    {"glass-specular", &palette::kGlowCyan, 0.85},     //   the neon-blue highlight where light hits the edge
    {"glass-bounce", &palette::kGlowCyan, 0.28},       //   the fainter light bouncing off the far edge
    {"glass-thickness", &palette::kGlowCyan, 0.12},    //   the inner edge line that makes it look thick
    {"glass-shade", &palette::kBgMain, 0.30},          //   the slight shadow inside the bottom
    {"danger-wash", &palette::kDanger, 0.10},          // behind a warning that can't be undone
    {"danger-line", &palette::kDanger, 0.55},          //   and its outline
    {"glass-accent-top", &palette::kColorPrimary, 0.30},   // chosen pill (tabs): blue glass, lighter at
    {"glass-accent-bottom", &palette::kColorDeepBlue, 0.55}, //   the top and deeper at the bottom,
    {"glass-accent-line", &palette::kColorPrimary, 0.65},  //   with a soft blue outline (like a chosen row)
};

// One of the swatches above, as a colour.
QColor swatch(const char* name);

}  // namespace glass

// Paints a glass panel ("liquid glass"): the window's background behind it, frosted; a light
// tint; a sheen at the top; a bright highlight on the top-left of the edge and a fainter one
// bouncing off the bottom-right; and a thin inner edge, so the glass looks thick. Without a
// `panel` (or a background to show) it falls back to a plain see-through tint.
void paintGlassPanel(QPainter& painter, const QRectF& rect, qreal radius, const QWidget* panel = nullptr);

// Makes `panel` draw itself as glass instead of its stylesheet background. Its children are
// drawn as usual, on top.
void makeGlass(QWidget* panel, qreal radius = 14);

}  // namespace vault::ui
