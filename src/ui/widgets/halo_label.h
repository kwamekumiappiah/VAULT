#pragma once

#include <QLabel>

namespace vault::ui {

// A label for text on the banner (the page's title, the line under it, the date and time):
// a soft outline in the page's background colour, so it stays readable over any picture.
// Dark around light text in the dark theme, light around dark text in the light one; the
// colour is read on each paint, so it follows a theme switch at once. Plain text only.
class HaloLabel : public QLabel {
public:
    using QLabel::QLabel;

protected:
    void paintEvent(QPaintEvent* event) override;
};

}  // namespace vault::ui
