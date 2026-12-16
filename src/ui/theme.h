#pragma once

#include <QFont>

#include "ui/typography.h"

class QApplication;

namespace vault::ui {

// Applies VAULT's look: the Fusion style, the bundled Inter and JetBrains Mono fonts, and
// the stylesheet, with every "@name" placeholder filled from palette.h and typography.h.
void applyTheme(QApplication& app);

// Bold, letter-spaced font for the "VAULT" wordmark, `pixelSize` px tall.
QFont wordmarkFont(int pixelSize);

// JetBrains Mono at body size, for passwords and technical text set from code.
QFont monoFont();

// Inter at one of the type scale's levels (size and weight), for text painted from code
// (e.g. the entry list's rows). Widgets get theirs from the stylesheet instead.
QFont uiFont(const type::Level& level);

}  // namespace vault::ui
