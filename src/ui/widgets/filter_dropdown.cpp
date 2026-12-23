#include "ui/widgets/filter_dropdown.h"
#include "ui/text.h"

#include <QApplication>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QStyle>
#include <QVBoxLayout>
#include <QVariantAnimation>
#include <algorithm>

#include "core/search.h"
#include "ui/icons.h"
#include "ui/motion.h"
#include "ui/palette.h"
#include "ui/widgets/elided_label.h"

namespace vault::ui {

namespace {

constexpr int kMinWidth = 240;   // px
constexpr int kMaxRowsHeight = 300;  // px: longer lists scroll
constexpr int kDrop = 8;         // px: it drops this far into place while fading in
constexpr int kGap = 6;          // px between the chip and the panel

void repolish(QWidget* widget) {
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
}

}  // namespace

FilterDropdown::FilterDropdown(QWidget* window) : QFrame(window) {
    setObjectName("filterDropdown");
    setFocusPolicy(Qt::StrongFocus);  // arrows, Space and Enter while there is no narrow box
    hide();

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 10, 8, 8);
    layout->setSpacing(6);

    heading_ = new QLabel(this);
    heading_->setObjectName("dropHeading");
    heading_->setContentsMargins(8, 0, 8, 2);
    layout->addWidget(heading_);

    narrow_ = new QLineEdit(this);
    narrow_->setObjectName("dropNarrow");
    narrow_->setPlaceholderText(Text::tr("Type to narrow down"));
    narrow_->setClearButtonEnabled(true);
    narrow_->installEventFilter(this);  // arrows and Enter move through the rows
    connect(narrow_, &QLineEdit::textChanged, this, [this] { narrowRows(); });
    layout->addWidget(narrow_);

    scroll_ = new QScrollArea(this);
    scroll_->setObjectName("dropScroll");
    scroll_->setWidgetResizable(true);
    scroll_->setFrameShape(QFrame::NoFrame);
    scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    rowsHost_ = new QWidget(scroll_);
    rowsHost_->setObjectName("dropRows");
    rows_ = new QVBoxLayout(rowsHost_);
    rows_->setContentsMargins(0, 0, 0, 0);
    rows_->setSpacing(2);
    rows_->addStretch(1);
    scroll_->setWidget(rowsHost_);
    layout->addWidget(scroll_);

    empty_ = new QLabel(this);
    empty_->setObjectName("dropEmpty");
    empty_->setAlignment(Qt::AlignCenter);
    empty_->setContentsMargins(8, 10, 8, 12);
    layout->addWidget(empty_);

    // Fades in while dropping into place (kFast), like the command palette.
    auto* fade = new QGraphicsOpacityEffect(this);
    fade->setOpacity(1.0);
    setGraphicsEffect(fade);
    opening_ = new QVariantAnimation(this);
    opening_->setDuration(motion::kFast);
    opening_->setEasingCurve(motion::easing());
    opening_->setStartValue(0.0);
    opening_->setEndValue(1.0);
    connect(opening_, &QVariantAnimation::valueChanged, this, [this, fade](const QVariant& value) {
        const qreal t = value.toReal();
        fade->setOpacity(t);
        move(x(), targetY_ - static_cast<int>(kDrop * (1.0 - t)));
    });
}

void FilterDropdown::open(QWidget* anchor, const QString& heading, std::vector<FilterOption> options,
                          bool searchable, const QString& emptyText, bool single) {
    anchor_ = anchor;
    single_ = single;
    options_ = std::move(options);
    emptyText_ = emptyText;
    heading_->setText(heading);
    narrow_->setVisible(searchable && !options_.empty());
    {
        const QSignalBlocker block(narrow_);
        narrow_->clear();
    }
    rebuildRows();
    current_ = -1;

    raise();
    show();
    place();
    qApp->installEventFilter(this);  // a click anywhere else closes it
    if (narrow_->isVisible()) {
        narrow_->setFocus();
    } else {
        setFocus();
    }

    auto* fade = static_cast<QGraphicsOpacityEffect*>(graphicsEffect());
    opening_->stop();
    if (motion::enabled()) {
        fade->setOpacity(0.0);
        move(x(), targetY_ - kDrop);
        opening_->start();
    } else {
        fade->setOpacity(1.0);
    }
}

void FilterDropdown::dismiss() {
    if (!isVisible()) {
        return;
    }
    qApp->removeEventFilter(this);
    opening_->stop();
    hide();
    for (QPushButton* row : rowButtons_) {
        row->deleteLater();  // labels and counts don't stay behind (e.g. after a lock)
    }
    rowButtons_.clear();
    options_.clear();
    if (anchor_ && anchor_->window()->isActiveWindow()) {
        anchor_->setFocus();  // the keyboard goes back to the chip that opened it
    }
}

void FilterDropdown::rebuildRows() {
    for (QPushButton* row : rowButtons_) {
        rows_->removeWidget(row);
        row->deleteLater();
    }
    rowButtons_.clear();
    for (std::size_t i = 0; i < options_.size(); ++i) {
        const FilterOption& option = options_[i];
        auto* row = new QPushButton(rowsHost_);
        row->setObjectName("dropRow");
        row->setFocusPolicy(Qt::NoFocus);  // the keyboard stays in the narrow box / the panel
        row->setCursor(Qt::PointingHandCursor);
        row->setFixedHeight(34);
        auto* parts = new QHBoxLayout(row);
        parts->setContentsMargins(10, 0, 10, 0);
        parts->setSpacing(10);
        auto* tick = new QLabel(row);
        tick->setObjectName("dropTick");
        tick->setFixedSize(18, 18);
        tick->setAlignment(Qt::AlignCenter);
        parts->addWidget(tick);
        if (!option.icon.isEmpty()) {
            auto* glyph = new QLabel(row);
            glyph->setPixmap(iconPixmap(option.icon, QColor(palette::kTextSecondary), 16));
            parts->addWidget(glyph);
        }
        // A long name (e.g. a 24-letter tag) ends in "..." and shows in full on hover.
        auto* text = new ElidedLabel(option.label, row, row);
        text->setObjectName("dropText");
        parts->addWidget(text, 1);
        if (option.count >= 0) {
            auto* count = new QLabel(QString::number(option.count), row);
            count->setObjectName("dropCount");
            parts->addWidget(count);
        }
        for (QLabel* label : row->findChildren<QLabel*>()) {
            label->setAttribute(Qt::WA_TransparentForMouseEvents);
        }
        connect(row, &QPushButton::clicked, this, [this, i] { toggle(i); });
        rows_->insertWidget(rows_->count() - 1, row);  // before the stretch
        rowButtons_.push_back(row);

        tick->setProperty("round", single_);  // one choice only: round ticks, like radio buttons
        showTick(i);
    }
    narrowRows();
}

void FilterDropdown::narrowRows() {
    const std::u32string wanted = core::fold(narrow_->text().trimmed().toStdString());
    int shown = 0;
    for (std::size_t i = 0; i < rowButtons_.size(); ++i) {
        const bool match = wanted.empty() || core::fold(options_[i].label.toStdString()).find(wanted) != std::u32string::npos;
        rowButtons_[i]->setVisible(match);
        shown += match ? 1 : 0;
    }
    empty_->setText(options_.empty() ? emptyText_ : Text::tr("No matches"));
    empty_->setVisible(shown == 0);
    scroll_->setVisible(shown > 0);
    setCurrent(-1);
    if (isVisible()) {
        place();  // the panel's height follows the rows
    }
}

std::vector<std::size_t> FilterDropdown::visibleRows() const {
    std::vector<std::size_t> visible;
    for (std::size_t i = 0; i < rowButtons_.size(); ++i) {
        if (!rowButtons_[i]->isHidden()) {
            visible.push_back(i);
        }
    }
    return visible;
}

void FilterDropdown::toggle(std::size_t index) {
    if (index >= options_.size()) {
        return;
    }
    options_[index].checked = !options_[index].checked;
    showTick(index);
    if (single_ && options_[index].checked) {
        for (std::size_t other = 0; other < options_.size(); ++other) {
            if (other != index && options_[other].checked) {
                options_[other].checked = false;
                showTick(other);
            }
        }
    }
    QStringList checked;
    for (const FilterOption& option : options_) {
        if (option.checked) {
            checked << option.value;
        }
    }
    emit changed(checked);
}

void FilterDropdown::showTick(std::size_t index) {
    // An empty rounded box, or a filled blue one with a white check.
    QLabel* tick = rowButtons_[index]->findChild<QLabel*>("dropTick");
    tick->setProperty("checked", options_[index].checked);
    tick->setPixmap(options_[index].checked ? iconPixmap("check", QColor(palette::kTextPrimary), 14) : QPixmap());
    repolish(tick);
}

void FilterDropdown::setCurrent(int visibleIndex) {
    const std::vector<std::size_t> visible = visibleRows();
    if (visibleIndex >= static_cast<int>(visible.size())) {
        visibleIndex = static_cast<int>(visible.size()) - 1;
    }
    current_ = visibleIndex;
    for (std::size_t i = 0; i < rowButtons_.size(); ++i) {
        const bool on = current_ >= 0 && visible[static_cast<std::size_t>(current_)] == i;
        if (rowButtons_[i]->property("current").toBool() != on) {
            rowButtons_[i]->setProperty("current", on);
            repolish(rowButtons_[i]);
        }
        if (on) {
            scroll_->ensureWidgetVisible(rowButtons_[i], 0, 4);
        }
    }
}

void FilterDropdown::place() {
    QWidget* host = parentWidget();
    if (host == nullptr || !anchor_) {
        return;
    }
    const QPoint below = anchor_->mapTo(host, QPoint(0, anchor_->height() + kGap));
    const int width = std::max(kMinWidth, anchor_->width());
    // The rows' natural height, up to kMaxRowsHeight; then the panel around them.
    rows_->activate();
    const int rowsHeight = std::min(kMaxRowsHeight, rowsHost_->sizeHint().height());
    scroll_->setFixedHeight(rowsHeight);
    layout()->activate();
    const int height = sizeHint().height();
    const int x = std::clamp(below.x(), 8, std::max(8, host->width() - width - 8));
    targetY_ = below.y();
    setGeometry(x, opening_->state() == QAbstractAnimation::Running ? y() : targetY_, width, height);
}

void FilterDropdown::keyPressEvent(QKeyEvent* event) {
    const std::vector<std::size_t> visible = visibleRows();
    switch (event->key()) {
    case Qt::Key_Escape:
        dismiss();
        return;
    case Qt::Key_Down:
        setCurrent(std::min(current_ + 1, static_cast<int>(visible.size()) - 1));
        return;
    case Qt::Key_Up:
        setCurrent(std::max(current_ - 1, visible.empty() ? -1 : 0));
        return;
    case Qt::Key_Space:
    case Qt::Key_Return:
    case Qt::Key_Enter:
        if (current_ < 0 && !visible.empty()) {
            setCurrent(0);  // nothing highlighted yet: the first row
        }
        if (current_ >= 0) {
            toggle(visible[static_cast<std::size_t>(current_)]);
        }
        return;
    default:
        QFrame::keyPressEvent(event);
    }
}

bool FilterDropdown::eventFilter(QObject* watched, QEvent* event) {
    if (watched == narrow_ && event->type() == QEvent::KeyPress) {
        auto* key = static_cast<QKeyEvent*>(event);
        const bool move = key->key() == Qt::Key_Down || key->key() == Qt::Key_Up;
        const bool pick = key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter;
        if (move || pick || key->key() == Qt::Key_Escape) {
            keyPressEvent(key);  // Space still types a space in the box
            return true;
        }
    }
    if (event->type() == QEvent::MouseButtonPress && watched->isWidgetType()) {
        auto* widget = static_cast<QWidget*>(watched);
        if (widget != this && !isAncestorOf(widget)) {
            const QPoint at = static_cast<QMouseEvent*>(event)->globalPosition().toPoint();
            const bool onChip = anchor_ && anchor_->rect().contains(anchor_->mapFromGlobal(at));
            dismiss();
            return onChip;  // a click on its own chip only closes it (it doesn't reopen)
        }
    }
    if ((event->type() == QEvent::Resize || event->type() == QEvent::Move) && watched == window()) {
        dismiss();  // the chip moved away from under it
    }
    return QFrame::eventFilter(watched, event);
}

}  // namespace vault::ui
