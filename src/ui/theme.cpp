#include "ui/theme.h"

#include <QApplication>

namespace vault::ui {

namespace {
const char* const kDarkStyleSheet = R"(
QWidget            { background-color: #1e1f22; color: #e6e6e6; font-size: 10pt; }
QLabel#screenTitle { font-size: 24pt; font-weight: 600; }
QLabel#hint        { color: #9aa0a6; }
QLineEdit          { background: #2b2d31; border: 1px solid #3c3f45; border-radius: 6px; padding: 8px; }
QLineEdit:focus    { border-color: #4f8cff; }
QPushButton        { background: #2b2d31; border: 1px solid #3c3f45; border-radius: 6px; padding: 8px 16px; }
QPushButton:hover  { background: #34373c; }
QPushButton#primaryButton          { background: #4f8cff; border: none; color: #ffffff; font-weight: 600; }
QPushButton#primaryButton:hover    { background: #6a9dff; }
QPushButton#primaryButton:disabled { background: #2b2d31; color: #6b6f76; }
)";
}  // namespace

void applyDarkTheme(QApplication& app) {
    app.setStyle("Fusion");
    app.setStyleSheet(kDarkStyleSheet);
}

}  // namespace vault::ui
