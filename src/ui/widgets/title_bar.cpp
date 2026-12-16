#include "ui/widgets/title_bar.h"

#include <QColor>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QSignalBlocker>
#include <QStyle>
#include <QToolButton>

#include "ui/icons.h"
#include "ui/palette.h"

namespace vault::ui {

namespace {

constexpr int kHeight = 56;
constexpr int kIconSize = 16;
constexpr int kSearchHeight = 40;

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
    setFixedHeight(kHeight);

    search_ = new QLineEdit(this);
    search_->setObjectName("globalSearch");
    search_->setPlaceholderText("Search vault...   (Ctrl+K)");
    search_->setClearButtonEnabled(true);
    search_->addAction(icon("search", QColor(palette::kTextMuted), kIconSize), QLineEdit::LeadingPosition);
    search_->setFixedHeight(kSearchHeight);
    search_->setMinimumWidth(320);
    search_->setMaximumWidth(560);

    auto* minimizeButton = makeWindowButton("minus", "Minimize", this);
    maximizeButton_ = makeWindowButton("square", "Maximize", this);
    maximizeButton_->setToolTip({});  // Windows shows its snap-layouts menu here instead
    auto* closeButton = makeWindowButton("x", "Close", this);
    closeButton->setObjectName("closeButton");

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(16, 0, 8, 0);
    layout->setSpacing(4);
    layout->addStretch(1);
    layout->addWidget(search_, 2);
    layout->addStretch(1);
    layout->addWidget(minimizeButton);
    layout->addWidget(maximizeButton_);
    layout->addWidget(closeButton);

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
    return (kHeight - kSearchHeight) / 2;  // the search box is centred in the bar
}

void TitleBar::setSearchEnabled(bool enabled) {
    if (!enabled) {
        const QSignalBlocker blocker(search_);
        search_->clear();  // a search term can reveal which sites are in the vault
    }
    search_->setVisible(enabled);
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
