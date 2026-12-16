#pragma once

#include <QFont>

class QApplication;

namespace vault::ui {

// Applies VAULT's look: the Fusion style, the Segoe UI Variable font and the stylesheet,
// with every "@name" colour placeholder filled from palette.h.
void applyTheme(QApplication& app);

// Bold, letter-spaced font for the "VAULT" wordmark.
QFont wordmarkFont(int pointSize);

}  // namespace vault::ui
