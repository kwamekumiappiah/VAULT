#include "ui/theme.h"

#include <QApplication>
#include <QWidget>
#include <QFont>
#include <QFontDatabase>
#include <QStringList>
#include <QtGlobal>
#include <string>
#include <utility>
#include <vector>

#include "core/text_template.h"
#include "ui/glass.h"
#include "ui/icons.h"
#include "ui/palette.h"
#include "ui/typography.h"

namespace vault::ui {

namespace {

// The stylesheet, written with "@name" placeholders: colours from docs/design/palette.md
// (palette.h) and type from docs/design/typography.md (typography.h: @size-*, @weight-*,
// @font-mono). applyTheme() fills them in. No hex colours or font sizes written here.
const char* const kStyleTemplate = R"(
QMainWindow#appWindow { background-color: @bg-main; }  /* appRoot paints the lit background itself */
QWidget  { color: @text-primary; }
/* Tooltips and menus: Windows rounds them and draws their outline (see native_window.cpp). */
QToolTip { background-color: @bg-elevated; color: @text-primary; border: none; padding: 2px 6px;
           font-size: @size-caption; font-weight: @weight-caption; }

/* Title bar */
QWidget#titleBar          { background: transparent; }  /* no bar: the search sits right on the window */
QLineEdit#globalSearch    { background-color: @glass-solid; border: 1px solid @border-default; border-radius: 10px; padding: 8px 12px;
                            font-size: @size-subtitle; font-weight: @weight-subtitle; }  /* over the banner: mostly solid */
QLineEdit#globalSearch:focus { border-color: @color-cyan; }
QToolButton#windowButton, QToolButton#closeButton { background: transparent; border: none; border-radius: 6px; }
QToolButton#windowButton:hover, QToolButton#windowButton[hovered="true"] { background-color: @bg-elevated; }
QToolButton#closeButton:hover  { background-color: @danger; }

/* Text */
QLabel#hint          { color: @text-muted; font-size: @size-secondary; font-weight: @weight-secondary; }
QLabel#subtitle      { color: @text-secondary; font-size: @size-subtitle; font-weight: @weight-subtitle; }
QLabel#pageTitle     { font-size: @size-title; font-weight: @weight-title; }
QLabel#pageSubtitle  { color: @text-primary; font-size: @size-lead; font-weight: @weight-lead; }
QLabel#cardTitle     { font-size: @size-card; font-weight: @weight-card; }
QLabel#detailTitle   { font-size: @size-section; font-weight: @weight-section; }
QLabel#fieldName     { color: @text-secondary; font-size: @size-secondary; font-weight: @weight-secondary; }
QLabel#passwordValue { font-family: @font-mono; font-size: @size-body; }
QLabel[tone="good"]  { color: @success; }
QLabel[tone="warn"]  { color: @warning; }
QLabel[tone="bad"]   { color: @danger; }

/* Panels and cards */
/* The sidebar, list, detail, dashboard and unlock cards are glass, painted in code (glass.cpp). */
QWidget#pageHeader   { background: transparent; }  /* "My Vault" sits right on the banner */
QLabel#heroDate      { color: @text-primary; font-size: @size-body; font-weight: @weight-body; }
QLabel#heroTime      { font-size: @size-card; font-weight: @weight-card; }

/* Sidebar navigation */
QScrollArea#navScroll, QWidget#navContent { background: transparent; border: none; }
/* outline: none switches off Fusion's square focus frame; these rows draw their own rounded one. */
QPushButton#navItem, QPushButton#navHeader { background: transparent; border: none; border-radius: 10px; padding: 0; outline: none; }
/* Hover: a step lighter than the sidebar card (@bg-secondary) so it shows */
QPushButton#navItem:hover:enabled:!checked, QPushButton#navHeader:hover { background-color: @glass-hover; }
QPushButton#navItem[menuOpen="true"]:!checked { background-color: @bg-elevated; }  /* its menu is open */
QPushButton#navItem[sliding="true"]:!checked  { background-color: @bg-elevated; }  /* moving to a new place */
QPushButton#navItem:checked  { background-color: @color-deep-blue; }  /* selected navigation: blue */
QPushButton#navItem:disabled { background: transparent; }
QPushButton#navItem:focus:!checked, QPushButton#navHeader:focus { border: 1px solid @border-default; }
QPushButton#navPage          { background-color: @color-primary; border: none; border-radius: 12px; padding: 0; }
QPushButton#navPage:hover    { background-color: @color-blue; }
QPushButton#navPage[current="false"]       { background-color: transparent; }
QPushButton#navPage[current="false"]:hover { background-color: @glass-hover; }
QWidget#dropLine             { background-color: @color-primary; border-radius: 1px; }  /* where a dragged category lands */
QLabel#navText               { color: @text-primary; font-size: @size-nav; font-weight: @weight-nav; }
QLabel#navText[active="true"] { color: @text-primary; }
QLabel#navText:disabled      { color: @text-disabled; }
QLabel#navPageText           { color: @text-primary; font-size: @size-nav; font-weight: @weight-item; }
QLabel#navPageText[current="true"] { color: @text-on-accent; }
/* Badges use @bg-card so they stay visible on a hovered row */
QLabel#countBadge            { background-color: @bg-card; color: @text-primary; border-radius: 8px;
                               padding: 0 8px; min-width: 12px;
                               font-size: @size-label; font-weight: @weight-label; }
QLabel#countBadge[active="true"] { background-color: @color-primary; color: @text-on-accent; }
QFrame#divider               { background-color: @border-subtle; border: none; }

/* Sidebar status card */
QFrame#statusCard         { background-color: @glass-inner; border: 1px solid @glass-line; border-radius: 14px; }
QFrame#statusCard QLabel  { background: transparent; }
QLabel#statusTitle        { font-size: @size-body; font-weight: @weight-body; }
QFrame#statusCard QLabel#hint { font-size: @size-caption; font-weight: @weight-caption; color: @text-secondary; }
QLabel#shortcutHint       { color: @text-muted; font-size: @size-caption; font-weight: @weight-caption; }
QPushButton#lockButton    { padding: 0; }
QToolButton#powerButton   { background-color: @glass-raised; border: 1px solid @glass-line; border-radius: 10px; }
QToolButton#powerButton:hover { background-color: @bg-card; }

QPushButton#navAction            { background: transparent; border: none; border-radius: 10px; padding: 0; }
QPushButton#navAction:hover      { background-color: @bg-elevated; }
QPushButton#navAction:focus      { border: 1px solid @border-default; outline: none; }
QLabel#navActionText             { color: @color-sky; font-size: @size-nav; font-weight: @weight-nav; }
QToolButton#rowMenuButton        { background-color: @bg-card; border: none; border-radius: 6px; }
QToolButton#rowMenuButton:hover  { background-color: @color-deep-blue; }
/* On a selected row the row itself is deep blue, so "⋯" lights up in the bright accent instead
   (the same blue as that row's count badge). */
QToolButton#rowMenuButton[active="true"]:hover { background-color: @color-primary; }

/* Menus */
/* Menus draw their own 12 px corners (the window is see-through; see native_window.cpp) */
QMenu                  { background-color: @bg-elevated; border: 1px solid @border-default; border-radius: 12px;
                         padding: 6px; }
QMenu::item            { padding: 8px 20px 8px 12px; border-radius: 6px; color: @text-primary; }
QMenu::item:selected   { background-color: @bg-card; }
QMenu::icon            { padding-left: 6px; }

/* Dialogs */
QDialog#vaultDialog    { background-color: @bg-panel; }
QLabel#dialogTitle     { font-size: @size-card; font-weight: @weight-card; }
QLabel#fieldError      { color: @danger; font-size: @size-caption; font-weight: @weight-caption; }
QLabel#fieldNote       { color: @color-sky; font-size: @size-caption; font-weight: @weight-caption; }
QLabel#fieldNote[warning="true"] { color: @warning; }
QLabel#strengthHint    { color: @text-secondary; font-size: @size-caption; font-weight: @weight-caption; }
/* Delete category (C3): two choice cards, a red warning with a typed check, a draining bar */
QFrame#choiceCard      { background-color: @bg-secondary; border: 1px solid @border-subtle; border-radius: 12px; }
QFrame#choiceCard:hover { border-color: @border-default; }
QFrame#choiceCard[chosen="true"] { border-color: @color-primary; background-color: @bg-elevated; }
QFrame#choiceCard[chosen="true"][danger="true"] { border-color: @danger; background-color: @danger-wash; }
QFrame#choiceCard QLabel, QFrame#choiceCard QRadioButton { background: transparent; }
QRadioButton#deleteChoice { font-size: @size-nav; font-weight: @weight-nav; color: @text-primary; spacing: 10px; }
QRadioButton#deleteChoice::indicator { width: 16px; height: 16px; border-radius: 9px;
                                       border: 1px solid @border-default; background-color: @bg-main; }
QRadioButton#deleteChoice::indicator:checked { border-color: @color-primary;
    background: qradialgradient(cx: 0.5, cy: 0.5, radius: 0.5, fx: 0.5, fy: 0.5,
                                stop: 0 @text-primary, stop: 0.38 @text-primary, stop: 0.48 @color-primary, stop: 1 @color-primary); }
QFrame#choiceCard[danger="true"] QRadioButton#deleteChoice::indicator:checked { border-color: @danger;
    background: qradialgradient(cx: 0.5, cy: 0.5, radius: 0.5, fx: 0.5, fy: 0.5,
                                stop: 0 @text-primary, stop: 0.38 @text-primary, stop: 0.48 @danger, stop: 1 @danger); }
QLabel#choiceText      { color: @text-secondary; font-size: @size-secondary; font-weight: @weight-secondary; }
QWidget#dangerBox      { background-color: @danger-wash; border: 1px solid @danger-line; border-radius: 12px; }
QWidget#dangerBox QLabel { background: transparent; }
QLabel#dangerText      { color: @text-primary; font-size: @size-secondary; font-weight: @weight-body; }
QLabel#confirmLabel    { color: @text-secondary; font-size: @size-secondary; font-weight: @weight-secondary; }
QLabel#confirmCode     { font-family: @font-mono; font-size: @size-body; color: @text-primary; letter-spacing: 2px;
                         background-color: @bg-main; border: 1px solid @danger-line; border-radius: 7px; padding: 3px 9px; }
QLineEdit#confirmEdit  { font-family: @font-mono; letter-spacing: 2px; }
QLabel#recoveryCode    { font-family: @font-mono; font-size: @size-section; color: @text-primary; letter-spacing: 1px;
                         background-color: @bg-main; border: 1px solid @glass-line; border-radius: 10px;
                         padding: 14px 12px; }
QLineEdit#recoveryEdit { font-family: @font-mono; letter-spacing: 1px; }
QLineEdit#confirmEdit:focus { border-color: @danger; }
QLabel#countdownText   { color: @text-primary; font-size: @size-secondary; font-weight: @weight-body; }
QFrame#previewCard     { background-color: @bg-secondary; border: 1px solid @border-subtle; border-radius: 10px; }
QFrame#previewCard QLabel { background: transparent; }
QFrame#previewCard QLabel#countBadge { background-color: @bg-card; }  /* keeps its pill, as in the sidebar */
QLabel#previewName     { font-weight: @weight-item; }
QListWidget#iconList   { background-color: @bg-secondary; border: 1px solid @border-subtle; border-radius: 10px; padding: 2px; }
QListWidget#iconList::item { background-color: @bg-panel; border: 1px solid @border-subtle; border-radius: 9px; margin: 0; padding: 0; }
QListWidget#iconList::item:hover:!selected { background-color: @bg-elevated; }
/* The grid's scrollbar sits as close to the icons as the frame does on the left. */
QListWidget#iconList QScrollBar:vertical { width: 10px; margin: 2px 2px 2px 2px; }
QListWidget#iconList::item:selected { background-color: @color-primary; border: 1px solid @color-cyan; }  /* white icon, cyan glow */
/* Group chips above the icon grid: the current group is filled blue */
QPushButton#groupChip          { background-color: @bg-panel; border: 1px solid @border-subtle; border-radius: 9px;
                                 padding: 5px 8px; color: @text-secondary; outline: none;
                                 font-size: @size-caption; font-weight: @weight-caption; }
QPushButton#groupChip:hover:!checked { background-color: @bg-elevated; color: @text-primary; }
QPushButton#groupChip:checked  { background-color: @color-primary; border-color: @color-primary; color: @text-on-accent; }
QPushButton#groupChip:focus    { border-color: @color-cyan; }
QPushButton#groupChip:disabled { background-color: transparent; color: @text-disabled; }
/* The dialog's close button: like the window's, smaller */
QToolButton#dialogClose        { background: transparent; border: none; border-radius: 6px; }
QToolButton#dialogClose:hover  { background-color: @danger; }
/* Preview rows look like sidebar rows, but never react to the mouse */
QPushButton#previewRow         { background: transparent; border: none; border-radius: 10px; padding: 0; }
QToolButton#pageButton { background-color: @bg-secondary; border: 1px solid @border-subtle; border-radius: 8px; }
QToolButton#pageButton:hover    { background-color: @bg-elevated; }
QToolButton#pageButton:disabled { background-color: transparent; border-color: transparent; }
QLabel#pageTitleLabel  { color: @text-secondary; font-size: @size-label; font-weight: @weight-label; }
QPushButton#dangerButton       { background-color: @danger; border: none; color: @text-on-accent; }
QPushButton#dangerButton:hover { background-color: @danger; border: 1px solid @text-on-accent; }
QPushButton#dangerButton:disabled { background-color: @bg-elevated; color: @text-disabled; border: none; }

/* Inputs */
QLineEdit       { background-color: @bg-secondary; border: 1px solid @border-default; border-radius: 10px;
                  padding: 8px 12px; selection-background-color: @color-primary;
                  font-size: @size-body; font-weight: 400; }
/* Focused: cyan border on a slightly lifted surface (Qt stylesheets have no glow; R4 adds real glows). */
QLineEdit:focus { border-color: @color-cyan; background-color: @bg-panel; }

/* Buttons */
QPushButton          { background-color: @bg-elevated; border: 1px solid @border-default; border-radius: 9px;
                       padding: 8px 16px; font-size: @size-label; font-weight: @weight-label; }
QPushButton:hover    { background-color: @bg-card; }
QPushButton:disabled { color: @text-disabled; }
QPushButton#primaryButton          { background-color: @color-primary; border: none; color: @text-on-accent; }
QPushButton#primaryButton:hover    { background-color: @color-blue; }
QPushButton#primaryButton:disabled { background-color: @bg-elevated; color: @text-disabled; }
QPushButton#smallButton            { padding: 4px 12px; border-radius: 8px; }

/* Lists */
QListView, QListWidget             { background: transparent; border: none; outline: 0; }
QListView::item, QListWidget::item { padding: 8px 12px; border-radius: 10px; border: 1px solid transparent; }
QListView::item:hover:!selected, QListWidget::item:hover:!selected { background-color: @bg-elevated; }
QListView::item:selected, QListWidget::item:selected {
    background-color: @bg-elevated; border: 1px solid @color-primary; color: @text-primary; }

/* Scrollbars */
QScrollBar:vertical                 { background: transparent; width: 16px; margin: 2px 2px 2px 8px; } /* 8 px gap from the rows */
QScrollBar::handle:vertical         { background: @border-default; border-radius: 3px; min-height: 24px; }
QScrollBar::handle:vertical:hover   { background: @bg-card; }
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }

/* Entry list card (R3), measured from the reference: a dark card, the rows a step lighter */
/* listCard and detailCard: glass, painted in code */
/* Tabs are pills: [icon] name [count]. The chosen one is blue (and glows, set in code). */
QPushButton#listTab          { background: transparent; border: 1px solid transparent; border-radius: 10px;
                               padding: 0; outline: none; }
QPushButton#listTab:hover:!checked { background-color: @glass-hover; }
QPushButton#listTab:checked  { background: transparent; }  /* the sliding pill behind it shows through */
QWidget#tabHighlight         { background: qlineargradient(x1: 0, y1: 0, x2: 0, y2: 1,
                                                           stop: 0 @glass-accent-top, stop: 1 @glass-accent-bottom);
                               border: 1px solid @glass-accent-line; border-radius: 10px; }  /* blue-tinted glass */
QPushButton#listTab:focus    { border-color: @color-cyan; }
QLabel#tabText               { background: transparent; color: @text-secondary; font-size: @size-nav; font-weight: @weight-nav; }
QLabel#tabText[active="true"] { color: @text-primary; }
QLabel#tabBadge              { background-color: @bg-elevated; border-radius: 8px; padding: 1px 0px; color: @text-primary;
                               font-size: @size-label; font-weight: @weight-label; }
QLabel#tabBadge[active="true"] { background-color: @glass-accent-bottom; }
/* Search: taller, with a 20 px icon (a child label) and a "Ctrl + F" key-cap at the right */
QLineEdit#listSearch         { padding-left: 44px; padding-right: 10px; background-color: @glass-raised;
                               border-color: @glass-line; font-size: @size-subtitle; font-weight: @weight-subtitle; }
QLineEdit#listSearch:focus   { border-color: @color-cyan; background-color: @glass-hover; }
QLabel#keycap                { background-color: @bg-elevated; border: 1px solid @glass-line; border-radius: 7px; padding: 3px 9px;
                               color: @text-secondary; font-size: @size-label; font-weight: @weight-caption; }
QToolButton#listTool         { background-color: @glass-raised; border: 1px solid @glass-line; border-radius: 10px; }  /* like the search box */
QToolButton#listTool:hover   { background-color: @glass-hover; }
QToolButton#listTool:focus   { border-color: @color-cyan; }
QToolButton#listTool:disabled { background-color: transparent; }
QToolButton#listTool[active="true"] { background-color: @color-primary; }
QToolButton#listTool::menu-indicator { image: none; width: 0; }
QToolButton#newItem          { background-color: @color-primary; border: 1px solid @color-primary; border-radius: 10px; }
QToolButton#newItem:hover    { background-color: @color-blue; }
QToolButton#newItem:focus    { border-color: @color-cyan; }
QListView#entryList          { background: transparent; }
QListView#entryList::item    { padding: 0; border: none; background: transparent; }  /* the row delegate draws the card */
/* A thin scrollbar floating over the rows' right edge (OverlayScrollBar) */
QScrollBar#overlayScroll                { background: transparent; width: 8px; margin: 0; }
QScrollBar#overlayScroll::handle:vertical { background: @bg-card; border-radius: 3px; min-height: 32px; margin: 0 1px; }
QScrollBar#overlayScroll::handle:vertical:hover { background: @border-default; }
QScrollBar#overlayScroll::add-line:vertical, QScrollBar#overlayScroll::sub-line:vertical { height: 0; }
QScrollBar#overlayScroll::add-page:vertical, QScrollBar#overlayScroll::sub-page:vertical { background: transparent; }
QLabel#listFooter            { color: @text-secondary; font-size: @size-subtitle; font-weight: @weight-subtitle; }

/* Entry detail (R3): header card, tabs, field cards, footer */
QFrame#detailHeader          { background: transparent; border: none; }  /* W3: straight on the item's banner */
QFrame#detailHeader QLabel   { background: transparent; }
QLabel#detailSubtitle        { color: @text-secondary; font-size: @size-secondary; font-weight: @weight-secondary; }
QFrame#actionBar             { background-color: @glass-solid; border: 1px solid @glass-line; border-radius: 10px; }  /* over the banner: darker, less see-through */
QToolButton#actionButton, QToolButton#fieldButton { background: transparent; border: none; border-radius: 8px; outline: none; }
QToolButton#actionButton:hover:enabled, QToolButton#fieldButton:hover:enabled { background-color: @bg-card; }
QToolButton#actionButton:focus, QToolButton#fieldButton:focus { border: 1px solid @color-cyan; }
QToolButton#actionButton:disabled, QToolButton#fieldButton:disabled { background: transparent; }
QPushButton#detailTab        { background: transparent; border: none; border-radius: 8px; padding: 8px 6px;
                               color: @text-secondary; font-size: @size-nav; font-weight: @weight-nav; outline: none; }
QPushButton#detailTab:hover  { background-color: @glass-hover; color: @text-primary; }
QPushButton#detailTab:checked { color: @text-primary; }
QPushButton#detailTab:focus  { border: 1px solid @color-cyan; }
QFrame#tabLine               { background-color: @border-default; border: none; }
QWidget#tabUnderline         { background-color: @color-primary; border-radius: 1px; }
QScrollArea#detailScroll, QScrollArea#detailScroll > QWidget > QWidget { background: transparent; border: none; }
QFrame#fieldCard             { background-color: @glass-inner; border: 1px solid @glass-line; border-radius: 12px; }
QFrame#fieldCard QLabel      { background: transparent; }
QLabel#fieldValue            { font-size: @size-body; font-weight: @weight-body; }
QLabel#fieldValue[empty="true"] { color: @text-muted; }
QLabel#linkValue             { color: @color-sky; font-size: @size-body; font-weight: @weight-body; }
QFrame#categoryChip          { background-color: @bg-card; border: 1px solid @border-default; border-radius: 9px; }
QFrame#categoryChip QLabel   { font-size: @size-label; font-weight: @weight-label; color: @text-primary; }
QLabel#tagPill               { background-color: @color-deep-blue; border-radius: 9px; padding: 3px 10px;
                               color: @color-sky; font-size: @size-caption; font-weight: @weight-caption; }
QFrame#fieldCard QLabel#tagPill { background-color: @color-deep-blue; }
QToolButton#addTag           { background: transparent; border: 1px dashed @border-default; border-radius: 9px;
                               padding: 2px 10px; color: @color-sky; font-size: @size-caption; font-weight: @weight-caption; }
QToolButton#addTag:hover     { border-color: @color-sky; background-color: @glass-hover; }

/* Dashboard (R4): Vault Health, Quick Actions, Insights; and the Security page */
QLabel#healthCheck           { color: @text-secondary; font-size: @size-secondary; font-weight: @weight-body; background: transparent; }
/* "N credentials need a look": no box on hover (the icon stays lined up with the checks above);
   the words turn sky blue instead, so it still reads as something to click. */
QPushButton#healthIssuesRow  { background: transparent; border: none; padding: 0; text-align: left; outline: none; }
QPushButton#healthIssuesRow[link="true"]:hover QLabel#healthCheck, QPushButton#healthIssuesRow[link="true"]:focus QLabel#healthCheck { color: @color-sky; }
QPushButton#quickAction      { background-color: @glass-inner; border: 1px solid @glass-line; border-radius: 12px;
                               color: @text-primary; font-size: @size-label; font-weight: @weight-label; padding: 8px 6px; }
QPushButton#quickAction:hover   { background-color: @glass-hover; border-color: @color-sky; }
QPushButton#quickAction:pressed { background-color: @bg-card; }
QPushButton#quickAction:focus   { outline: none; }
QPushButton#cardArrow        { background: transparent; border: none; border-radius: 8px; padding: 4px; }
QPushButton#cardArrow:hover  { background-color: @bg-elevated; }
QFrame#insightsFine          { background-color: @glass-inner; border: 1px solid @color-primary; border-radius: 12px; }
QFrame#insightsFine QLabel   { background: transparent; }
QLabel#insightsFineTitle     { color: @text-primary; font-size: @size-body; font-weight: @weight-label; }
QLabel#insightsFineText      { color: @text-secondary; font-size: @size-caption; font-weight: @weight-caption; }

/* Security Center (R5): tiles, score, checks, quick actions, overview chart, recommendations */
QScrollArea#securityScroll, QScrollArea#securityScroll > QWidget > QWidget#securityBody { background: transparent; border: none; }
QLabel#securityIconTile      { background-color: @glass-raised; border: 1px solid @glass-line; border-radius: 10px; }
QLabel#securityTileLabel     { background: transparent; color: @text-primary; font-size: @size-body; font-weight: @weight-body; }
QLabel#securityTileValue     { background: transparent; color: @text-primary; font-size: @size-section; font-weight: @weight-section; }
/* A value's colour by its meaning (security_cards.cpp setTone); named, so it wins over the rules above */
QLabel#securityTileValue[tone="success"], QLabel#securityCheckState[tone="success"] { color: @success; }
QLabel#securityTileValue[tone="warning"], QLabel#securityCheckState[tone="warning"] { color: @warning; }
QLabel#securityTileValue[tone="danger"],  QLabel#securityCheckState[tone="danger"]  { color: @danger; }
QLabel#securityTileValue[tone="info"],    QLabel#securityCheckState[tone="info"]    { color: @info; }
QLabel#securityTileValue[tone="muted"],   QLabel#securityCheckState[tone="muted"]   { color: @text-muted; }
QLabel#securityScoreText     { background: transparent; color: @text-secondary; font-size: @size-body; font-weight: @weight-secondary; }
QLabel#securityCheckName     { background: transparent; color: @text-primary; font-size: @size-body; font-weight: @weight-body; }
QLabel#securityCheckState    { background: transparent; font-size: @size-body; font-weight: @weight-body; }
QPushButton#securityAction   { background-color: @glass-inner; border: 1px solid @glass-line; border-radius: 10px;
                               color: @text-primary; font-size: @size-body; font-weight: @weight-body;
                               padding: 0 14px; text-align: left; }
QPushButton#securityAction:hover    { background-color: @glass-hover; border-color: @color-sky; }
QPushButton#securityAction:pressed  { background-color: @bg-card; }
QPushButton#securityAction:focus    { outline: none; border-color: @color-cyan; }
QPushButton#securityAction[primary="true"]       { background-color: @color-primary; border-color: @color-primary; color: @text-on-accent; }
QPushButton#securityAction[primary="true"]:hover { background-color: @color-blue; border-color: @color-cyan; }
QPushButton#securityAction[primary="true"]:disabled { background-color: @color-deep-blue; border-color: @color-blue;
                                                      color: @text-secondary; }
QPushButton#securityLink     { background: transparent; border: none; padding: 0; color: @color-sky;
                               font-size: @size-secondary; font-weight: @weight-secondary; }
QPushButton#securityLink:hover { color: @color-cyan; }
QPushButton#securityLink:focus { outline: none; color: @color-cyan; }
QLabel#overviewName          { background: transparent; color: @text-primary; font-size: @size-body; font-weight: @weight-body; }
QLabel#overviewShare         { background: transparent; color: @text-primary; font-size: @size-body; font-weight: @weight-body; }
QFrame#recommendationRow     { background-color: @glass-inner; border: 1px solid @glass-line; border-radius: 12px; }
QFrame#recommendationRow QLabel { background: transparent; }
QLabel#recommendationTitle   { color: @text-primary; font-size: @size-subsection; font-weight: @weight-label; }
QLabel#recommendationText    { color: @text-secondary; font-size: @size-secondary; font-weight: @weight-secondary; }
QPushButton#reviewButton     { background-color: @glass-raised; border: 1px solid @color-blue; border-radius: 10px;
                               color: @text-primary; padding: 8px 22px; font-size: @size-label; font-weight: @weight-label; }
QPushButton#reviewButton:hover { background-color: @color-deep-blue; border-color: @color-cyan; }
QPushButton#reviewButton:focus { outline: none; border-color: @color-cyan; }

/* Detail card with nothing chosen: the welcome panel */
QLabel#welcomeTitle          { color: @text-primary; font-size: @size-card; font-weight: @weight-card; }
QLabel#welcomeText           { color: @text-secondary; font-size: @size-body; font-weight: @weight-secondary; }
QFrame#statTile              { background-color: @glass-inner; border: 1px solid @glass-line; border-radius: 12px; }
QFrame#statTile QLabel       { background: transparent; }
QLabel#statNumber            { color: @text-primary; font-size: @size-section; font-weight: @weight-section; }
QLabel#statCaption           { color: @text-muted; font-size: @size-caption; font-weight: @weight-caption; }
QFrame#welcomeSection        { background-color: @glass-inner; border: 1px solid @glass-line; border-radius: 12px; }
QFrame#welcomeSection QLabel { background: transparent; }
QLabel#welcomeSectionTitle   { color: @text-secondary; font-size: @size-label; font-weight: @weight-label; }
QLabel#welcomeEmpty          { color: @text-muted; font-size: @size-caption; font-weight: @weight-caption; }
QPushButton#welcomeRow, QPushButton#attentionRow {
                               background: transparent; border: none; border-radius: 8px; padding: 0; text-align: left; }
QPushButton#welcomeRow:hover, QPushButton#attentionRow:hover { background-color: @bg-elevated; }
QPushButton#welcomeRow:pressed, QPushButton#attentionRow:pressed { background-color: @bg-card; }
QPushButton#welcomeRow:focus, QPushButton#attentionRow:focus { outline: none; }
QLabel#welcomeRowTitle       { color: @text-primary; font-size: @size-body; font-weight: @weight-body; }
QLabel#welcomeRowDetail      { color: @text-muted; font-size: @size-caption; font-weight: @weight-caption; }
QLabel#attentionText         { color: @text-primary; font-size: @size-secondary; font-weight: @weight-body; }
QPushButton#attentionRow[fine="true"] QLabel#attentionText { color: @text-muted; }
QPushButton#welcomeTag       { background-color: @bg-elevated; color: @color-sky; border: 1px solid @border-default;
                               border-radius: 13px; padding: 0 12px; font-size: @size-label; font-weight: @weight-label; }
QPushButton#welcomeTag:hover { background-color: @bg-card; border-color: @color-sky; }
QPushButton#welcomeTagMore   { background: transparent; color: @text-secondary; border: 1px dashed @border-default;
                               border-radius: 13px; padding: 0 10px; font-size: @size-caption; }
QPushButton#welcomeTagMore:hover { color: @text-primary; border-color: @color-sky; }

/* Entry editor (M8): the form shown in the detail card while adding or editing an item */
QLabel#editorCaption         { color: @text-secondary; font-size: @size-caption; font-weight: @weight-caption; }
QLabel#editorPreviewTitle    { color: @text-primary; font-size: @size-card; font-weight: @weight-card; }
QLabel#editorPreviewTitle[placeholder="true"] { color: @text-muted; }
QLabel#editorCheck           { color: @text-muted; font-size: @size-caption; font-weight: @weight-caption; }
QLabel#editorCheck[met="true"] { color: @text-secondary; }
QLabel#editorCounter         { color: @text-muted; font-size: @size-caption; font-weight: @weight-caption; }
QLabel#editorCounter[over="true"] { color: @danger; }
QLabel#editorFootnote        { color: @text-muted; font-size: @size-caption; font-weight: @weight-caption; }
QLabel#fieldError[state="hint"] { color: @warning; }
QListView#completerPopup     { background-color: @bg-elevated; border: 1px solid @border-default; padding: 4px;
                               color: @text-primary; font-size: @size-body; outline: none; }
QListView#completerPopup::item { padding: 7px 10px; border-radius: 6px; }
QListView#completerPopup::item:selected { background-color: @bg-card; color: @text-primary; }
QLineEdit#passwordEdit       { font-family: @font-mono; lineedit-password-character: 9679; }  /* a round dot (U+25CF) */
QComboBox#editorCombo        { background-color: @bg-secondary; border: 1px solid @border-default; border-radius: 10px;
                               padding: 0 12px; color: @text-primary; font-size: @size-body; }
QComboBox#editorCombo:focus, QComboBox#editorCombo:on { border-color: @color-cyan; }
QComboBox#editorCombo::drop-down { border: none; width: 30px; }
QComboBox#editorCombo QAbstractItemView { background-color: @bg-panel; border: 1px solid @border-default; padding: 4px;
                               color: @text-primary; selection-background-color: @color-deep-blue; outline: none; }
QPlainTextEdit#editorNotes   { background-color: @bg-secondary; border: 1px solid @border-default; border-radius: 10px;
                               padding: 6px 8px; color: @text-primary; font-size: @size-body; }
QPlainTextEdit#editorNotes:focus { border-color: @color-cyan; }
QPlainTextEdit#noteView      { background: transparent; border: none; padding: 0; color: @text-primary;
                               font-size: @size-body; font-weight: @weight-body; }
QFrame#tagInput              { background-color: @bg-secondary; border: 1px solid @border-default; border-radius: 10px; }
QFrame#tagInput[focused="true"] { border-color: @color-cyan; }
QFrame#tagInput[invalid="true"], QLineEdit[invalid="true"], QLineEdit[invalid="true"]:focus { border-color: @danger; }
QFrame#searchHistory         { background-color: @bg-panel; border: 1px solid @border-default; border-radius: 10px; }
QFrame#searchHistory QLabel  { background: transparent; }
QLabel#historyTitle          { color: @text-muted; font-size: @size-caption; font-weight: @weight-caption; }
QPushButton#historyClear     { background: transparent; border: none; color: @color-sky; padding: 2px 8px;
                               font-size: @size-caption; font-weight: @weight-caption; }
QPushButton#historyClear:hover { color: @text-primary; }
QPushButton#historyRow       { background: transparent; border: none; border-radius: 7px; text-align: left;
                               padding: 6px 8px; color: @text-primary; font-size: @size-body; font-weight: @weight-body; }
QPushButton#historyRow:hover { background-color: @bg-elevated; }
/* Filter chips (Gmail-style) under the list's search box; active = deep blue with its value and an ×. */
QWidget#filterBar, QScrollArea#filterScroll, QWidget#filterRow { background: transparent; border: none; }
QPushButton#filterChip       { background-color: @glass-inner; border: 1px solid @glass-line; border-radius: 15px; }
QPushButton#filterChip:hover, QPushButton#filterChip:focus { border-color: @border-default; background-color: @bg-elevated; }
QPushButton#filterChip[active="true"] { background-color: @color-deep-blue; border-color: @color-blue; }
QPushButton#filterChip QLabel { background: transparent; }
QLabel#chipText              { color: @text-secondary; font-size: @size-caption; font-weight: @weight-caption; }
QPushButton#filterChip:hover QLabel#chipText { color: @text-primary; }
QPushButton#filterChip[active="true"] QLabel#chipText { color: @text-primary; }
QToolButton#chipClear        { background: transparent; border: none; border-radius: 9px; }
QToolButton#chipClear:hover  { background-color: @color-blue; }
QPushButton#clearFilters     { background: transparent; border: none; color: @color-sky; padding: 0 8px;
                               font-size: @size-caption; font-weight: @weight-caption; }
QPushButton#clearFilters:hover, QPushButton#clearFilters:focus { color: @text-primary; }
QToolButton#chipArrow        { background-color: @bg-elevated; border: 1px solid @border-default; border-radius: 15px; }
QToolButton#chipArrow:hover  { background-color: @bg-card; }
/* The dropdown a chip opens, drawn like the command palette. */
QFrame#pickStrip             { background-color: @bg-elevated; border: 1px solid @color-blue; border-radius: 14px; }
QFrame#pickStrip QLabel      { background: transparent; }
QLabel#pickText              { color: @text-primary; font-size: @size-body; font-weight: @weight-label; }
QFrame#filterDropdown        { background-color: @bg-panel; border: 1px solid @border-default; border-radius: 14px; }
QFrame#filterDropdown QLabel { background: transparent; }
QLabel#dropHeading           { color: @text-muted; font-size: @size-caption; font-weight: @weight-caption; }
QLineEdit#dropNarrow         { padding: 6px 10px; }
QScrollArea#dropScroll, QWidget#dropRows { background: transparent; border: none; }
QPushButton#dropRow          { background: transparent; border: 1px solid transparent; border-radius: 8px; text-align: left; }
QPushButton#dropRow:hover    { background-color: @bg-elevated; }
QPushButton#dropRow[current="true"] { background-color: @color-deep-blue; border-color: @color-blue; }
QLabel#dropTick              { border: 1px solid @border-default; border-radius: 5px; background-color: @bg-secondary; }
QLabel#dropTick[checked="true"] { background-color: @color-primary; border-color: @color-primary; }
QLabel#dropTick[round="true"] { border-radius: 9px; }
QLabel#dropText              { color: @text-primary; font-size: @size-body; font-weight: @weight-body; }
QLabel#dropCount             { color: @text-muted; font-size: @size-caption; font-weight: @weight-caption; }
QLabel#dropEmpty             { color: @text-muted; font-size: @size-body; }
/* Settings page (settings_page.cpp) */
QPushButton#settingsSection   { background: transparent; border: none; border-radius: 12px; padding: 0; text-align: left; outline: none; }
QPushButton#settingsSection:hover:!checked { background-color: @glass-hover; }
QPushButton#settingsSection:checked { background-color: @color-primary; }
QLabel#settingsSectionTitle   { background: transparent; color: @text-primary; font-size: @size-nav; font-weight: @weight-nav; }
QLabel#settingsSectionHint    { background: transparent; color: @text-muted; font-size: @size-caption; font-weight: @weight-caption; }
QLabel#settingsSectionHint[selected="true"] { color: @text-on-accent; }
QLabel#settingsSectionTitle[selected="true"] { color: @text-on-accent; }
QLabel#settingsSectionIcon    { background: transparent; }
QLabel#settingsGroupTitle     { color: @text-primary; font-size: @size-subsection; font-weight: @weight-subsection; background: transparent; }
QFrame#settingsGroup          { background-color: @glass-inner; border: 1px solid @border-subtle; border-radius: 12px; }
QFrame#settingsGroup QWidget#settingsRow { background: transparent; }
QFrame#settingsGroup QLabel   { background: transparent; }
QLabel#settingsRowTitle       { color: @text-primary; font-size: @size-body; font-weight: @weight-body; }
QLabel#settingsRowTitle:disabled, QLabel#settingsRowHint:disabled { color: @text-disabled; }
QLabel#settingsRowHint        { color: @text-muted; font-size: @size-secondary; font-weight: @weight-secondary; }
QLabel#settingsValue          { color: @text-secondary; font-size: @size-body; font-weight: @weight-label; }
QPushButton#themeTile         { background-color: @bg-secondary; border: 1px solid @border-default; border-radius: 12px; padding: 0; }
QPushButton#themeTile:checked { background-color: @color-deep-blue; border: 2px solid @color-cyan; }
QPushButton#themeTile:disabled { background-color: @bg-secondary; border-color: @border-subtle; }
QLabel#themeTileText          { background: transparent; color: @text-primary; font-size: @size-label; font-weight: @weight-label; }
QLabel#themeTileTextOff       { background: transparent; color: @text-disabled; font-size: @size-label; font-weight: @weight-label; }
QPushButton#dataRow           { background-color: @glass-inner; border: 1px solid @border-subtle; border-radius: 12px; padding: 0; text-align: left; }
QPushButton#dataRow QLabel    { background: transparent; }
QLabel#dataRowTitle           { color: @text-primary; font-size: @size-body; font-weight: @weight-label; }
QLabel#dataRowTitle:disabled  { color: @text-disabled; font-weight: @weight-body; }
QLabel#dataRowHint            { color: @text-primary; font-size: @size-secondary; font-weight: @weight-secondary; }
QLabel#dataRowHint:disabled   { color: @text-disabled; }
/* Backups dialog (B1) */
QLabel#backupSection          { color: @text-secondary; font-size: @size-secondary; font-weight: @weight-label; }
QFrame#backupRow              { background-color: @glass-inner; border: 1px solid @border-subtle; border-radius: 12px; }
QFrame#backupRow QLabel       { background: transparent; }
QLabel#backupMissing          { color: @warning; font-size: @size-secondary; font-weight: @weight-secondary; }
QScrollArea#backupList, QWidget#backupListContent { background: transparent; }
QPushButton#primaryButton[small="true"] { padding: 5px 14px; border-radius: 8px; }
QPushButton#dataRow:hover:enabled   { background-color: @glass-hover; border-color: @color-sky; }
QPushButton#dataRow:pressed:enabled { background-color: @bg-elevated; }
QFrame#statusCard QLabel#hint[warning="true"] { color: @warning; }

/* First-run setup (M13) */
QLabel#setupTitle        { color: @text-primary; font-size: @size-section; font-weight: @weight-section; }
QLabel#setupNote         { color: @text-muted; font-size: @size-caption; font-weight: @weight-caption; }
QLabel#setupNote[warning="true"] { color: @warning; }
QLabel#setupNote[met="true"]     { color: @success; }
QFrame#setupNeeds        { background-color: @glass-inner; border: 1px solid @border-subtle; border-radius: 12px; }
QLabel#setupNeed         { color: @text-secondary; font-size: @size-secondary; font-weight: @weight-secondary; }
QLabel#setupNeed[met="true"] { color: @success; }
QFrame#setupWarning      { background-color: @glass-inner; border: 1px solid @warning; border-radius: 12px; }
QFrame#setupWarning QLabel { background: transparent; }
QLabel#setupWarningText  { color: @text-secondary; font-size: @size-secondary; font-weight: @weight-secondary; }
QFrame#settingsGroup QLabel#keycap { background-color: @bg-elevated; font-family: @font-mono; }
QFrame#settingsConfirm        { background-color: @glass-inner; border: 1px solid @danger; border-radius: 12px; }
QFrame#settingsConfirm QLabel { background: transparent; }
/* Password Generator page (generator_page.cpp) */
QFrame#generatorCard QLabel  { background: transparent; }
QFrame#generatorCard QLabel#keycap { background-color: @bg-elevated; }  /* key caps keep their face */
QLabel#generatorLabel        { color: @text-primary; font-size: @size-body; font-weight: @weight-body; }
QLabel#generatorCaption      { color: @text-secondary; font-size: @size-secondary; font-weight: @weight-secondary; }
QLabel#generatorStepValue    { background-color: @bg-elevated; border: 1px solid @border-default; border-radius: 8px;
                               color: @text-primary; font-size: @size-body; font-weight: @weight-label; }
QToolButton#generatorStepButton { background-color: @bg-elevated; border: 1px solid @border-default; border-radius: 8px; }
QToolButton#generatorStepButton:hover { background-color: @bg-card; border-color: @color-sky; }
QToolButton#generatorStepButton:disabled { background-color: @bg-secondary; }
QSlider#generatorSlider       { min-height: 26px; }  /* the 22 px handle fits without being cut */
QSlider#generatorSlider::groove:horizontal { height: 8px; border-radius: 4px; background: @bg-elevated; }
QSlider#generatorSlider::sub-page:horizontal { border-radius: 4px; background: @color-primary; }
QSlider#generatorSlider::handle:horizontal { width: 22px; height: 22px; margin: -7px 0; border-radius: 11px;
                               background: @text-primary; border: 3px solid @color-primary; }
QFrame#generatedField        { background-color: @bg-secondary; border: 1px solid @border-default; border-radius: 12px; }
QLabel#generatedPassword     { font-family: @font-mono; font-size: @size-section; color: @text-primary; }
QToolButton#generatorFieldButton { background: transparent; border: none; border-radius: 8px; }
QToolButton#generatorFieldButton:hover { background-color: @bg-elevated; }
QLabel#generatorVerdict      { font-size: @size-body; font-weight: @weight-label; }
QLabel#generatorRule         { color: @text-primary; font-size: @size-body; font-weight: @weight-body; }
QPushButton[large="true"]    { font-size: @size-body; border-radius: 10px; padding: 0 18px; }
QPushButton[large="true"] QLabel#buttonText { font-size: @size-body; color: @text-primary; background: transparent; }
QPushButton#presetTile       { background-color: @bg-secondary; border: 1px solid @border-default; border-radius: 12px; padding: 0; }
QPushButton#presetTile:hover { background-color: @bg-elevated; }
QPushButton#presetTile:checked { background-color: @bg-elevated; border: 2px solid @color-cyan; }
QLabel#presetName            { color: @text-primary; font-size: @size-body; font-weight: @weight-label; }
QLabel#presetLine            { color: @text-secondary; font-size: @size-caption; font-weight: @weight-caption; }
QLabel#analysisName          { color: @text-primary; font-size: @size-body; font-weight: @weight-body; }
QLabel#analysisValue         { color: @warning; font-size: @size-body; font-weight: @weight-label; }
QLabel#analysisValue[good="true"] { color: @success; }
QFrame#historyRow            { background-color: @bg-secondary; border: 1px solid @border-subtle; border-radius: 10px; }
QLabel#historyPassword       { font-family: @font-mono; font-size: @size-body; color: @text-primary; }
QPushButton#clearHistory     { background: transparent; border: none; padding: 6px 4px; color: @text-primary;
                               font-size: @size-body; text-align: left; }
QPushButton#clearHistory:hover { color: @color-sky; }
QPushButton#clearHistory:disabled { color: @text-disabled; }
QLineEdit#generatorSymbols   { background-color: @bg-secondary; border: 1px solid @border-default; border-radius: 8px;
                               padding: 6px 10px; font-family: @font-mono; color: @text-primary; }
QLineEdit#generatorSymbols:focus { border-color: @color-cyan; }
QLineEdit#generatorSymbols:disabled { color: @text-disabled; }
QLineEdit#generatorStepEdit  { background-color: @bg-elevated; border: 1px solid @border-default; border-radius: 8px;
                               color: @text-primary; padding: 0; }
QLineEdit#generatorStepEdit:focus { border-color: @color-cyan; }
QLineEdit#generatorStepEdit:disabled { color: @text-disabled; background-color: @bg-secondary; }
QLabel#shapePreview          { font-family: @font-mono; font-size: @size-secondary; color: @color-sky;
                               background-color: @bg-secondary; border: 1px solid @border-default; border-radius: 8px;
                               padding: 8px 10px; }
QLabel#popoverPassword       { font-family: @font-mono; font-size: @size-body; color: @text-primary; }
/* Search options (the sliders button in the list's search box), drawn like the command palette. */
QFrame#searchOptions         { background-color: @bg-panel; border: 1px solid @border-default; border-radius: 14px; }
QFrame#searchOptions QLabel  { background: transparent; }
QScrollArea#optionsScroll, QWidget#optionsBody { background: transparent; border: none; }
QLabel#optionsTitle          { color: @text-primary; font-size: @size-subsection; font-weight: @weight-subsection; }
QLabel#optionLabel           { color: @text-muted; font-size: @size-caption; font-weight: @weight-caption; }
QLabel#optionHint            { color: @text-disabled; font-size: @size-caption; }
QPushButton#optionPill       { background-color: @bg-secondary; border: 1px solid @border-default; border-radius: 14px;
                               padding: 0 12px; color: @text-secondary; font-size: @size-caption; font-weight: @weight-caption; }
QPushButton#optionPill:hover { color: @text-primary; background-color: @bg-elevated; }
QPushButton#optionPill:checked { background-color: @color-deep-blue; border-color: @color-blue; color: @text-primary; }
QFrame#commandPalette        { background-color: @bg-panel; border: 1px solid @border-default; border-radius: 14px; }
QScrollArea#paletteScroll, QWidget#paletteRows { background: transparent; border: none; }
QLabel#paletteHeading        { background: transparent; color: @text-muted; padding: 6px 10px 2px 10px;
                               font-size: @size-caption; font-weight: @weight-caption; }
QPushButton#paletteRow       { background: transparent; border: 1px solid transparent; border-radius: 10px; text-align: left; }
QPushButton#paletteRow:hover { background-color: @bg-elevated; }
QPushButton#paletteRow[current="true"] { background-color: @color-deep-blue; border-color: @color-blue; }
QPushButton#paletteRow QLabel { background: transparent; }
QLabel#paletteIcon           { background-color: @bg-elevated; border-radius: 8px; }
QLabel#paletteTitle          { color: @text-primary; font-size: @size-body; font-weight: @weight-subsection; }
QLabel#paletteDetail         { color: @text-muted; font-size: @size-caption; font-weight: @weight-body; }
QLabel#paletteEmpty          { background: transparent; color: @text-muted; font-size: @size-body; }
QScrollArea#tagSuggestions   { background-color: @bg-panel; border: 1px solid @border-default; border-radius: 10px; }
QWidget#tagSuggestionContent { background: transparent; }
QPushButton#suggestionPill   { background-color: @color-deep-blue; border: 1px solid transparent; border-radius: 14px;
                               padding: 0 12px; color: @color-sky; font-size: @size-caption; font-weight: @weight-caption; }
QPushButton#suggestionPill:hover, QPushButton#suggestionPill[current="true"] { border-color: @color-sky; color: @text-primary; }
QPushButton#suggestionNew    { background: transparent; border: 1px dashed @color-sky; border-radius: 14px;
                               padding: 0 12px; color: @color-sky; font-size: @size-caption; font-weight: @weight-caption; }
QPushButton#suggestionNew:hover, QPushButton#suggestionNew[current="true"] { border-style: solid; background-color: @glass-hover; }
QLineEdit#tagInputBox, QLineEdit#tagInputBox:focus { background: transparent; border: none; padding: 0 4px; }
QFrame#tagChip               { background-color: @color-deep-blue; border-radius: 14px; }
QFrame#tagChip QLabel        { background: transparent; color: @color-sky; font-size: @size-caption; font-weight: @weight-caption; }
QToolButton#tagRemove        { background: transparent; border: none; border-radius: 9px; }
QToolButton#tagRemove:hover  { background-color: @color-primary; }
QFrame#detailFooter          { background-color: @glass-inner; border: 1px solid @glass-line; border-radius: 12px; }
QFrame#detailFooter QLabel   { background: transparent; }
QLabel#footerCaption         { color: @text-muted; font-size: @size-caption; font-weight: @weight-caption; }
QLabel#footerValue           { color: @text-secondary; font-size: @size-secondary; font-weight: @weight-secondary; }
QFrame#footerDivider         { background-color: @border-default; border: none; }

/* Toast */
QFrame#toast        { background-color: @bg-elevated; border: 1px solid @border-default; border-radius: 12px; }
QFrame#toast QLabel { background: transparent; }
QPushButton#toastAction       { background: transparent; border: 1px solid @color-sky; color: @color-sky; border-radius: 8px;
                                padding: 3px 12px; font-size: @size-label; font-weight: @weight-label; }
QPushButton#toastAction:hover { background-color: @bg-card; }
)";

// The bundled fonts (resources/fonts, SIL Open Font License 1.1), loaded into this app
// only; nothing is installed on Windows. If one fails, Qt falls back to a system font.
void loadFonts() {
    const char* const files[] = {
        ":/fonts/inter/Inter-Regular.ttf",          ":/fonts/inter/Inter-Medium.ttf",
        ":/fonts/inter/Inter-SemiBold.ttf",         ":/fonts/inter/Inter-Bold.ttf",
        ":/fonts/jetbrains-mono/JetBrainsMono-Regular.ttf",
        ":/fonts/jetbrains-mono/JetBrainsMono-Medium.ttf",
    };
    for (const char* file : files) {
        if (QFontDatabase::addApplicationFont(file) < 0) {
            qWarning("VAULT: could not load font %s", file);  // for developers (a debugger shows it)
        }
    }
}

}  // namespace

void applyTheme(QApplication& app) {
    app.setStyle("Fusion");
    loadFonts();

    // Inter at body size is the default for every widget; the stylesheet sets the other levels.
    QFont font(type::kFamilyUi);
    font.setPixelSize(type::kBody.px);
    font.setWeight(QFont::Weight(type::kBody.weight));
    // Smooth, unhinted text (like the design) instead of snapping letters to the pixel
    // grid, which makes Inter look thinner and tighter on Windows.
    font.setHintingPreference(QFont::PreferNoHinting);
    app.setFont(font);
    applyStyleSheet(app);
}

void applyStyleSheet(QApplication& app) {
    std::vector<std::pair<std::string, std::string>> values;
    for (const auto& swatch : palette::kAll) {
        values.emplace_back(swatch.name, *swatch.hex);
    }
    for (const type::Level& level : type::kAll) {
        values.emplace_back(std::string("size-") + level.name, std::to_string(level.px) + "px");
        values.emplace_back(std::string("weight-") + level.name, std::to_string(level.weight));
    }
    values.emplace_back("font-mono", std::string("\"") + type::kFamilyMono + "\"");
    for (const glass::Swatch& swatch : glass::kAll) {  // palette colours with transparency
        const QColor colour = glass::tint(*swatch.colour, swatch.opacity);
        values.emplace_back(swatch.name, QString("rgba(%1, %2, %3, %4)").arg(colour.red()).arg(colour.green())
                                             .arg(colour.blue()).arg(swatch.opacity, 0, 'f', 3).toStdString());
    }
    const core::TemplateResult result = core::fill_template(kStyleTemplate, values);
    for (const std::string& name : result.unknown) {
        qWarning("VAULT: stylesheet uses unknown name @%s", name.c_str());
    }
    app.setStyleSheet(QString::fromStdString(result.text));
}

void setColourTheme(QApplication& app, palette::Theme theme) {
    if (palette::theme() == theme) {
        return;
    }
    palette::setTheme(theme);
    applyStyleSheet(app);  // every @colour in the stylesheet
    recolourIcons();       // icons drawn once, when their screen was made
    for (QWidget* widget : QApplication::allWidgets()) {
        widget->update();  // painted parts read the palette as they paint
    }
}

QFont wordmarkFont(int pixelSize) {
    QFont font = QApplication::font();
    font.setPixelSize(pixelSize);
    font.setWeight(QFont::Bold);
    font.setLetterSpacing(QFont::AbsoluteSpacing, pixelSize * 0.47);  // measured from the reference
    return font;
}

QFont monoFont() {
    QFont font(type::kFamilyMono);
    font.setPixelSize(type::kBody.px);
    return font;
}

QFont uiFont(const type::Level& level) {
    QFont font(type::kFamilyUi);
    font.setPixelSize(level.px);
    font.setWeight(static_cast<QFont::Weight>(level.weight));
    return font;
}

}  // namespace vault::ui
