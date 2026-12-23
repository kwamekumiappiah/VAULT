#include "ui/widgets/filter_bar.h"
#include "ui/text.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QScrollArea>
#include <QScrollBar>
#include <QStyle>
#include <QToolButton>
#include <QWheelEvent>
#include <algorithm>

#include "ui/icons.h"
#include "ui/painting.h"
#include "ui/palette.h"

namespace vault::ui {

namespace {

constexpr int kChipHeight = 30;  // px: radius 15 gives fully round ends
constexpr int kMaxValueChars = 22;  // a longer value ("Tags: A very long tag…") is cut short
constexpr int kArrowStep = 160;  // px scrolled per arrow click
constexpr int kArrowGap = 6;     // px between an arrow and the chips beside it

void repolish(QWidget* widget) {
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
    for (QWidget* child : widget->findChildren<QWidget*>()) {
        child->style()->unpolish(child);
        child->style()->polish(child);
    }
}

}  // namespace

// --- FilterChip ---

FilterChip::FilterChip(const QString& name, const QString& iconName, bool dropdown, QWidget* parent)
    : QPushButton(parent), name_(name), iconName_(iconName), dropdown_(dropdown) {
    setObjectName("filterChip");
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::TabFocus);  // reachable with Tab; Space opens it
    setFixedHeight(kChipHeight);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);

    auto* parts = new QHBoxLayout(this);
    parts->setContentsMargins(12, 0, 8, 0);
    parts->setSpacing(6);
    icon_ = new QLabel(this);
    icon_->setVisible(!iconName.isEmpty());
    parts->addWidget(icon_);
    text_ = new QLabel(name, this);
    text_->setObjectName("chipText");
    parts->addWidget(text_);
    chevron_ = new QLabel(this);
    chevron_->setPixmap(iconPixmap("chevron-down", QColor(palette::kTextMuted), 14));
    chevron_->setVisible(dropdown);
    parts->addWidget(chevron_);
    clear_ = new QToolButton(this);
    clear_->setObjectName("chipClear");
    clear_->setIcon(vault::ui::icon("x", QColor(palette::kTextPrimary), 12));
    clear_->setIconSize(QSize(12, 12));
    clear_->setFixedSize(18, 18);
    clear_->setCursor(Qt::PointingHandCursor);
    clear_->setFocusPolicy(Qt::NoFocus);
    clear_->setToolTip(QString(Text::tr("Remove the %1 filter")).arg(name.toLower()));
    clear_->hide();
    connect(clear_, &QToolButton::clicked, this, &FilterChip::cleared);
    parts->addWidget(clear_);
    for (QLabel* label : {icon_, text_, chevron_}) {
        label->setAttribute(Qt::WA_TransparentForMouseEvents);
    }
    if (!dropdown) {
        parts->setContentsMargins(12, 0, 12, 0);  // nothing after the name
    }
    setState(false);
}

void FilterChip::setState(bool on, const QString& value) {
    on_ = on;
    QString shown = value;
    if (shown.size() > kMaxValueChars) {
        shown = shown.left(kMaxValueChars - 1) + QChar(0x2026);  // …
    }
    text_->setText(on && !value.isEmpty() ? QString("%1: %2").arg(name_, shown) : name_);
    setToolTip(on && !value.isEmpty() ? QString("%1: %2").arg(name_, value) : QString());
    if (!iconName_.isEmpty()) {
        const char* color = on ? palette::kColorSky : palette::kTextSecondary;
        icon_->setPixmap(iconPixmap(iconName_, QColor(color), 14));
    }
    chevron_->setVisible(dropdown_ && !on);
    // An on/off chip (Favorites) has no ×: clicking it again turns it off.
    clear_->setVisible(on && dropdown_);
    setProperty("active", on);
    repolish(this);
    updateGeometry();  // a longer label makes the chip wider
}

QSize FilterChip::sizeHint() const {
    return {layout()->sizeHint().width(), kChipHeight};
}

// --- FilterBar ---

FilterBar::FilterBar(QWidget* parent) : QWidget(parent) {
    setObjectName("filterBar");
    setFixedHeight(kChipHeight);

    scroll_ = new QScrollArea(this);
    scroll_->setObjectName("filterScroll");
    scroll_->setFrameShape(QFrame::NoFrame);
    scroll_->setWidgetResizable(true);
    scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll_->viewport()->installEventFilter(this);  // the mouse wheel scrolls sideways

    auto* row = new QWidget(scroll_);
    row->setObjectName("filterRow");
    auto* chips = new QHBoxLayout(row);
    chips->setContentsMargins(0, 0, 0, 0);
    chips->setSpacing(6);

    chips_[Category] = new FilterChip(Text::tr("Category"), {}, true, row);
    chips_[Tags] = new FilterChip(Text::tr("Tags"), {}, true, row);
    chips_[Favorites] = new FilterChip(Text::tr("Favorites"), "star", false, row);
    chips_[Missing] = new FilterChip(Text::tr("Missing"), {}, true, row);
    chips_[Updated] = new FilterChip(Text::tr("Updated"), {}, true, row);
    chips_[SearchIn] = new FilterChip(Text::tr("Search in"), {}, true, row);
    chips_[Category]->setToolTip({});
    for (int i = 0; i < ChipCount; ++i) {
        const auto which = static_cast<Chip>(i);
        chips->addWidget(chips_[i]);
        connect(chips_[i], &QPushButton::clicked, this, [this, which] { emit chipClicked(which); });
        connect(chips_[i], &FilterChip::cleared, this, [this, which] { emit chipCleared(which); });
    }

    clearAll_ = new QPushButton(Text::tr("Clear all"), row);
    clearAll_->setObjectName("clearFilters");
    clearAll_->setCursor(Qt::PointingHandCursor);
    clearAll_->setFocusPolicy(Qt::TabFocus);
    clearAll_->setFixedHeight(kChipHeight);
    clearAll_->setToolTip(Text::tr("Remove every filter (keeps the words you typed)"));
    clearAll_->hide();
    connect(clearAll_, &QPushButton::clicked, this, &FilterBar::clearAllClicked);
    chips->addWidget(clearAll_);
    chips->addStretch(1);
    scroll_->setWidget(row);
    // Where the row is cut off (beside an arrow), a half-shown chip still ends in a round curve.
    roundScrollCorners(scroll_, QMargins(), kChipHeight / 2.0);

    // Arrows at the ends, shown only while there is more to scroll to that way.
    const auto makeArrow = [this](const char* iconName, int direction) {
        auto* arrow = new QToolButton(this);
        arrow->setObjectName("chipArrow");
        arrow->setIcon(icon(iconName, QColor(palette::kTextPrimary), 14));
        arrow->setIconSize(QSize(14, 14));
        arrow->setFixedSize(kChipHeight, kChipHeight);
        arrow->setCursor(Qt::PointingHandCursor);
        arrow->setFocusPolicy(Qt::NoFocus);
        arrow->hide();
        connect(arrow, &QToolButton::clicked, this, [this, direction] {
            QScrollBar* bar = scroll_->horizontalScrollBar();
            bar->setValue(bar->value() + direction * kArrowStep);
        });
        return arrow;
    };
    left_ = makeArrow("chevron-left", -1);
    right_ = makeArrow("chevron-right", 1);
    QScrollBar* bar = scroll_->horizontalScrollBar();
    connect(bar, &QScrollBar::valueChanged, this, [this] { updateArrows(); });
    connect(bar, &QScrollBar::rangeChanged, this, [this] { updateArrows(); });
}

void FilterBar::setClearAllVisible(bool visible) {
    clearAll_->setVisible(visible);
}

void FilterBar::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    left_->move(0, 0);
    right_->move(width() - right_->width(), 0);
    updateArrows();
}

void FilterBar::updateArrows() {
    if (arranging_) {
        return;  // resizing the row below changes the scroll range, which calls this again
    }
    arranging_ = true;
    const QScrollBar* bar = scroll_->horizontalScrollBar();
    // Two passes: making room for an arrow narrows the row, which can change what is left to scroll.
    for (int pass = 0; pass < 2; ++pass) {
        const bool left = bar->value() > bar->minimum();
        const bool right = bar->value() < bar->maximum();
        left_->setVisible(left);
        right_->setVisible(right);
        const int start = left ? left_->width() + kArrowGap : 0;
        const int end = right ? right_->width() + kArrowGap : 0;
        scroll_->setGeometry(start, 0, std::max(0, width() - start - end), height());
    }
    left_->raise();
    right_->raise();
    arranging_ = false;
}

bool FilterBar::eventFilter(QObject* watched, QEvent* event) {
    if (watched == scroll_->viewport() && event->type() == QEvent::Wheel) {
        auto* wheel = static_cast<QWheelEvent*>(event);
        const QPoint delta = wheel->angleDelta();
        const int step = delta.x() != 0 ? delta.x() : delta.y();
        QScrollBar* bar = scroll_->horizontalScrollBar();
        if (bar->maximum() > 0 && step != 0) {
            bar->setValue(bar->value() - step / 2);
            return true;
        }
        return false;  // nothing to scroll: the list card's own scrolling is not stolen
    }
    return QWidget::eventFilter(watched, event);
}

}  // namespace vault::ui
