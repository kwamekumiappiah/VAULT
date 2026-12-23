#pragma once

#include <QColor>
#include <QIcon>
#include <QPixmap>
#include <QString>

namespace vault::ui {

// A Lucide icon from the resources (":/icons/<name>.svg"), drawn in `color` at `size`
// logical pixels and sharp at the screen's scaling. Results are cached.
// A missing name prints a warning and returns an empty pixmap.
QPixmap iconPixmap(const QString& name, const QColor& color, int size = 20);

// Same, as a QIcon whose disabled state is drawn in the palette's text-disabled colour,
// so greyed-out buttons get greyed-out icons automatically.
QIcon icon(const QString& name, const QColor& color, int size = 20);
// Same, greyed out in another palette colour (e.g. &palette::kColorSky) instead.
QIcon icon(const QString& name, const QColor& color, int size, const char* const* disabledColour);
// M17: after the theme changed, every icon drawn in a palette colour by the two functions above
// that a label, a button or an action (e.g. in a text box) shows is drawn again in that colour's
// new value.
void recolourIcons();
}  // namespace vault::ui
