#include "ui/widgets/title_bar.h"
#include "ui/text.h"

#include <QColor>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QLineEdit>
#include <QSignalBlocker>
#include <QStyle>
#include <QToolButton>

#include "ui/icons.h"
#include "ui/layout_metrics.h"
#include "ui/palette.h"

namespace vault::ui {

namespace {

constexpr int kIconSize = 16;

QToolButton* makeWindowButton(const QString& iconName, const QString& tooltip, QWidget* parent) {
    auto* button = new QToolButton(parent);
    button->setObjectName("windowButton");
    button->setIcon(icon(iconName, QColor(palette::kTextSecondary), kIconSize));
    button->setIconSize(QSize(kIconSize, kIconSize));
    button->setToolTip(tooltip);
    button->setFocusPolicy(Qt::NoFocus);
    button->setFixedSize(44, 32);
    return button;
}

}  // namespace

TitleBar::TitleBar(QWidget* window, QWidget* parent) : QWidget(parent) {
    setObjectName("titleBar");
    // A custom QWidget subclass only paints its stylesheet background with this attribute.
    setAttribute(Qt::WA_StyledBackground);
    setFixedHeight(layout::kTopBarHeight);

    search_ = new QLineEdit(this);
    search_->setObjectName("globalSearch");
    // Only a click or Ctrl+K puts the cursor here. Without this, when the control holding the focus
    // disappears (a button that hides, a preset tile being redrawn), Qt hands the focus on to the
    // next control in line, which was often this box. Tab skips it too (Ctrl+K is its key).
    search_->setFocusPolicy(Qt::ClickFocus);
    search_->setPlaceholderText(Text::tr("Search or jump to...   (Ctrl+K)"));
    search_->setClearButtonEnabled(true);
    search_->addAction(icon("search", QColor(palette::kTextMuted), kIconSize), QLineEdit::LeadingPosition);
    search_->setFixedHeight(layout::kSearchHeight);
    search_->setMinimumWidth(320);
    search_->setMaximumWidth(560);

    auto* minimizeButton = makeWindowButton("minus", Text::tr("Minimize"), this);
    maximizeButton_ = makeWindowButton("square", Text::tr("Maximize"), this);
    maximizeButton_->setToolTip({});  // Windows shows its snap-layouts menu here instead
    auto* closeButton = makeWindowButton("x", Text::tr("Close"), this);
    closeButton->setObjectName("closeButton");

    // The search box floats 16 px below the window's top; the window buttons sit higher, close
    // to the window's top edge (just below its resize zone).
    auto* searchColumn = new QVBoxLayout;
    searchColumn->setContentsMargins(0, layout::kSearchTop, 0, 0);
    searchColumn->addWidget(search_);
    searchColumn->addStretch(1);

    auto* buttonRow = new QHBoxLayout;
    buttonRow->setSpacing(4);
    buttonRow->addWidget(minimizeButton);
    buttonRow->addWidget(maximizeButton_);
    buttonRow->addWidget(closeButton);
    auto* buttonColumn = new QVBoxLayout;
    buttonColumn->setContentsMargins(0, layout::kWindowButtonsTop, 0, 0);
    buttonColumn->addLayout(buttonRow);
    buttonColumn->addStretch(1);

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(16, 0, 8, 0);
    layout->setSpacing(4);
    layout->addStretch(1);
    layout->addLayout(searchColumn, 2);
    layout->addStretch(1);
    layout->addLayout(buttonColumn);

    connect(search_, &QLineEdit::textChanged, this, &TitleBar::searchTextChanged);
    connect(minimizeButton, &QToolButton::clicked, window, &QWidget::showMinimized);
    // On Windows the maximize button's clicks come through AppWindow::nativeEvent; this
    // connection covers any other way the button gets clicked.
    connect(maximizeButton_, &QToolButton::clicked, this, &TitleBar::maximizeClicked);
    connect(closeButton, &QToolButton::clicked, window, &QWidget::close);
}

TitleBar::Hit TitleBar::hitTest(const QPoint& pos) const {
    if (maximizeButton_->geometry().contains(pos)) {
        return Hit::MaximizeButton;
    }
    // childAt() finds the control under pos; nothing there means empty bar space.
    return childAt(pos) == nullptr ? Hit::Caption : Hit::Content;
}

int TitleBar::contentTop() {
    return layout::kSearchTop;
}

void TitleBar::setSearchEnabled(bool enabled) {
    if (!enabled) {
        const QSignalBlocker blocker(search_);
        search_->clear();  // a search term can reveal which sites are in the vault
    }
    search_->setVisible(enabled);
}

void TitleBar::clearSearch() {
    const QSignalBlocker blocker(search_);
    search_->clear();
}

void TitleBar::focusSearch() {
    if (search_->isVisible()) {
        search_->setFocus();
        search_->selectAll();
    }
}

void TitleBar::setMaximized(bool maximized) {
    maximizeButton_->setIcon(icon(maximized ? "copy" : "square", QColor(palette::kTextSecondary), kIconSize));
}

void TitleBar::setMaximizeHovered(bool hovered) {
    if (hovered == maximizeHovered_) {
        return;
    }
    maximizeHovered_ = hovered;
    // Qt sees no mouse over this button any more (Windows owns it), so the stylesheet
    // uses a property instead of :hover. Re-polishing applies the changed property.
    maximizeButton_->setProperty("hovered", hovered);
    maximizeButton_->style()->unpolish(maximizeButton_);
    maximizeButton_->style()->polish(maximizeButton_);
}

}  // namespace vault::ui
