#include "ui/theme.h"

#include <QApplication>
#include <QStringList>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

#include "core/text_template.h"
#include "ui/palette.h"

namespace vault::ui {

namespace {

// The stylesheet, written with "@name" placeholders from docs/design/palette.md.
// applyTheme() fills them in from palette.h. No hex colours here.
const char* const kStyleTemplate = R"(
QMainWindow#appWindow, QWidget#appRoot { background-color: @bg-main; }
QWidget  { color: @text-primary; }
/* Tooltips and menus: Windows rounds them and draws their outline (see native_window.cpp). */
QToolTip { background-color: @bg-elevated; color: @text-primary; border: none; padding: 2px 6px; font-size: 9pt; }

/* Title bar */
QWidget#titleBar          { background-color: @bg-deep; border-bottom: 1px solid @border-subtle; }
QLineEdit#globalSearch    { background-color: @bg-secondary; border-radius: 10px; padding: 7px 10px; }
QToolButton#windowButton, QToolButton#closeButton { background: transparent; border: none; border-radius: 6px; }
QToolButton#windowButton:hover, QToolButton#windowButton[hovered="true"] { background-color: @bg-elevated; }
QToolButton#closeButton:hover  { background-color: @danger; }

/* Text */
QLabel#hint          { color: @text-muted; }
QLabel#subtitle      { color: @text-secondary; }
QLabel#pageTitle     { font-size: 22pt; font-weight: 700; }
QLabel#pageSubtitle  { color: @text-secondary; font-size: 11pt; }
QLabel#cardTitle     { font-size: 12pt; font-weight: 600; }
QLabel#detailTitle   { font-size: 18pt; font-weight: 600; }
QLabel#fieldName     { color: @text-muted; }
QLabel#passwordValue { font-family: "Consolas", monospace; }

/* Panels and cards */
QWidget#sidebarPanel { background-color: @bg-deep; border-right: 1px solid @border-subtle; }
QWidget#pageHeader   { background: qlineargradient(x1: 0, y1: 0, x2: 1, y2: 1,
                                                   stop: 0 @bg-secondary, stop: 1 @color-deep-blue);
                       border: 1px solid @border-default; border-radius: 14px; }
QFrame#card          { background-color: @bg-panel; border: 1px solid @border-default; border-radius: 14px; }

/* Sidebar navigation */
QScrollArea#navScroll, QWidget#navContent { background: transparent; border: none; }
QPushButton#navItem, QPushButton#navHeader { background: transparent; border: none; border-radius: 10px; padding: 0; }
QPushButton#navItem:hover, QPushButton#navHeader:hover { background-color: @bg-secondary; }
QPushButton#navItem:checked  { background-color: @bg-elevated; }
QPushButton#navItem:disabled { background: transparent; }
QPushButton#navItem:focus:!checked, QPushButton#navHeader:focus { border: 1px solid @border-default; }
QPushButton#navPage          { background-color: @color-primary; border: none; border-radius: 12px; padding: 0; }
QLabel#navText               { color: @text-secondary; }
QLabel#navText[active="true"] { color: @text-primary; }
QLabel#navText:disabled      { color: @text-disabled; }
QLabel#navPageText           { color: @text-primary; font-weight: 600; }
QLabel#countBadge            { background-color: @bg-elevated; color: @text-secondary; border-radius: 10px;
                               padding: 0 8px; font-size: 9pt; min-width: 12px; }
QLabel#countBadge[active="true"] { background-color: @color-deep-blue; color: @text-primary; }
QFrame#divider               { background-color: @border-subtle; border: none; }

/* Sidebar status card */
QFrame#statusCard         { background-color: @bg-panel; border: 1px solid @border-default; border-radius: 14px; }
QFrame#statusCard QLabel  { background: transparent; }
QLabel#statusTitle        { font-size: 11pt; font-weight: 600; }
QLabel#shortcutHint       { color: @text-muted; font-size: 9pt; }
QPushButton#lockButton    { padding: 0; }
QToolButton#powerButton   { background-color: @bg-elevated; border: 1px solid @border-default; border-radius: 10px; }
QToolButton#powerButton:hover { background-color: @bg-card; }

QPushButton#navAction            { background: transparent; border: none; border-radius: 10px; padding: 0; }
QPushButton#navAction:hover      { background-color: @bg-secondary; }
QPushButton#navAction:focus      { border: 1px solid @border-default; }
QLabel#navActionText             { color: @color-sky; }
QToolButton#rowMenuButton        { background-color: @bg-card; border: none; border-radius: 6px; }
QToolButton#rowMenuButton:hover  { background-color: @color-deep-blue; }

/* Menus */
QMenu                  { background-color: @bg-elevated; border: none; padding: 6px; }
QMenu::item            { padding: 7px 20px 7px 10px; border-radius: 6px; color: @text-primary; }
QMenu::item:selected   { background-color: @bg-card; }
QMenu::icon            { padding-left: 6px; }

/* Dialogs */
QDialog#vaultDialog    { background-color: @bg-panel; }
QLabel#dialogTitle     { font-size: 14pt; font-weight: 600; }
QLabel#fieldError      { color: @danger; }
QFrame#previewCard     { background-color: @bg-secondary; border: 1px solid @border-subtle; border-radius: 10px; }
QFrame#previewCard QLabel { background: transparent; }
QLabel#previewName     { font-weight: 600; }
QListWidget#iconList   { background-color: @bg-secondary; border: 1px solid @border-subtle; border-radius: 10px; padding: 2px; }
QListWidget#iconList::item { background-color: @bg-panel; border: 1px solid @border-subtle; border-radius: 9px; margin: 0; padding: 0; }
QListWidget#iconList::item:hover:!selected { background-color: @bg-elevated; }
QListWidget#iconList::item:selected { background-color: @bg-elevated; border: 1px solid @color-primary; }
QToolButton#pageButton { background-color: @bg-secondary; border: 1px solid @border-subtle; border-radius: 8px; }
QToolButton#pageButton:hover    { background-color: @bg-elevated; }
QToolButton#pageButton:disabled { background-color: transparent; border-color: transparent; }
QLabel#pageTitleLabel  { color: @text-secondary; font-size: 9pt; font-weight: 600; }
QPushButton#dangerButton       { background-color: @danger; border: none; color: @text-primary; font-weight: 600; }
QPushButton#dangerButton:hover { background-color: @danger; border: 1px solid @text-primary; }

/* Inputs */
QLineEdit       { background-color: @bg-secondary; border: 1px solid @border-default; border-radius: 10px;
                  padding: 8px 10px; selection-background-color: @color-primary; }
QLineEdit:focus { border-color: @color-primary; }

/* Buttons */
QPushButton          { background-color: @bg-elevated; border: 1px solid @border-default; border-radius: 10px;
                       padding: 8px 16px; }
QPushButton:hover    { background-color: @bg-card; }
QPushButton:disabled { color: @text-disabled; }
QPushButton#primaryButton          { background-color: @color-primary; border: none; color: @text-primary; font-weight: 600; }
QPushButton#primaryButton:hover    { background-color: @color-blue; }
QPushButton#primaryButton:disabled { background-color: @bg-elevated; color: @text-disabled; }
QPushButton#smallButton            { padding: 4px 10px; font-size: 9pt; border-radius: 8px; }

/* Lists */
QListView, QListWidget             { background: transparent; border: none; outline: 0; }
QListView::item, QListWidget::item { padding: 9px 10px; border-radius: 10px; border: 1px solid transparent; }
QListView::item:hover:!selected, QListWidget::item:hover:!selected { background-color: @bg-elevated; }
QListView::item:selected, QListWidget::item:selected {
    background-color: @bg-elevated; border: 1px solid @color-primary; color: @text-primary; }

/* Scrollbars */
QScrollBar:vertical                 { background: transparent; width: 16px; margin: 2px 2px 2px 8px; } /* 8 px gap from the rows */
QScrollBar::handle:vertical         { background: @border-default; border-radius: 3px; min-height: 24px; }
QScrollBar::handle:vertical:hover   { background: @bg-card; }
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }

/* Toast */
QFrame#toast        { background-color: @bg-elevated; border: 1px solid @border-default; border-radius: 12px; }
QFrame#toast QLabel { background: transparent; }
)";

}  // namespace

void applyTheme(QApplication& app) {
    app.setStyle("Fusion");

    // Segoe UI Variable ships with Windows 11; Segoe UI is the fallback on older systems.
    QFont font;
    font.setFamilies({"Segoe UI Variable Text", "Segoe UI"});
    font.setPointSizeF(10);
    app.setFont(font);

    std::vector<std::pair<std::string, std::string>> colours;
    for (const auto& swatch : palette::kAll) {
        colours.emplace_back(swatch.name, swatch.hex);
    }
    const core::TemplateResult result = core::fill_template(kStyleTemplate, colours);
    for (const std::string& name : result.unknown) {
        std::cerr << "VAULT: stylesheet uses unknown colour @" << name << '\n';
    }
    app.setStyleSheet(QString::fromStdString(result.text));
}

QFont wordmarkFont(int pointSize) {
    QFont font = QApplication::font();
    font.setPointSize(pointSize);
    font.setWeight(QFont::Bold);
    font.setLetterSpacing(QFont::AbsoluteSpacing, pointSize * 0.45);
    return font;
}

}  // namespace vault::ui
