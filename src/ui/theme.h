#pragma once

#include "ui/palette.h"

#include <QFont>

#include "ui/typography.h"

class QApplication;

namespace vault::ui {

// Applies VAULT's look: the Fusion style, the bundled Inter and JetBrains Mono fonts, and
// the stylesheet, with every "@name" placeholder filled from palette.h and typography.h.
void applyTheme(QApplication& app);
// The stylesheet alone, with the palette's current colours (applyTheme calls it).
void applyStyleSheet(QApplication& app);
// M17: switches to the dark or light colours at once: the palette, the stylesheet, every icon
// drawn in a palette colour, and a repaint of everything (widgets with a cached picture notice
// palette::generation() changing). Nothing to do if that theme is already showing.
void setColourTheme(QApplication& app, palette::Theme theme);

// Bold, letter-spaced font for the "VAULT" wordmark, `pixelSize` px tall.
QFont wordmarkFont(int pixelSize);

// JetBrains Mono at body size, for passwords and technical text set from code.
QFont monoFont();

// Inter at one of the type scale's levels (size and weight), for text painted from code
// (e.g. the entry list's rows). Widgets get theirs from the stylesheet instead.
QFont uiFont(const type::Level& level);

}  // namespace vault::ui
