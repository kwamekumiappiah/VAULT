#pragma once

class QApplication;

namespace vault::ui {

// One dark theme for now. Light/dark that follows Windows comes in M17.
void applyDarkTheme(QApplication& app);

}  // namespace vault::ui
