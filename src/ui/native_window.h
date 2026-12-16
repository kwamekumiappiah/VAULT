#pragma once

class QColor;
class QObject;
class QWidget;

namespace vault::ui {

// Asks Windows 11 to round a frameless window's corners like every other window
// (Windows squares them again when the window is maximized or snapped).
// Does nothing on other systems or on Windows 10.
void requestRoundedCorners(QWidget* window);

// Same, and also asks Windows to draw the window's thin outline in `border`.
// Used for dialogs, tooltips and menus so their outline matches the palette.
void requestRoundedCorners(QWidget* window, const QColor& border);

// Rounds every tooltip and pop-up menu VAULT shows, as Windows 11 does for its own.
// Call once at startup; `parent` owns the watcher it installs.
void roundAllPopups(QObject* parent);

}  // namespace vault::ui
