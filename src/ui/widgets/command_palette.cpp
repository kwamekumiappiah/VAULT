#include "ui/widgets/command_palette.h"
#include "ui/text.h"

#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>
#include <QVariantAnimation>
#include <algorithm>

#include "ui/icons.h"
#include "ui/motion.h"
#include "ui/painting.h"
#include "ui/palette.h"

namespace vault::ui {

namespace {

constexpr int kMaxHeight = 440;  // px: taller lists scroll
constexpr int kDrop = 8;         // px: it drops this far into place while fading in
constexpr int kIconBox = 30;     // px: monogram / action icon square

// `title` as rich text with the `marks` letters in cyan (everything else escaped, so a title
// can never inject markup).
QString markedTitle(const QString& title, const QList<QPoint>& marks) {
    QString html;
    int at = 0;
    for (const QPoint& mark : marks) {
        const int first = std::clamp(mark.x(), at, static_cast<int>(title.size()));
        const int last = std::clamp(mark.x() + mark.y(), first, static_cast<int>(title.size()));
        html += title.mid(at, first - at).toHtmlEscaped();
        html += QString("<span style=\"color:%1\">%2</span>")
                    .arg(QColor(palette::kColorCyan).name(), title.mid(first, last - first).toHtmlEscaped());
        at = last;
    }
    html += title.mid(at).toHtmlEscaped();
    return html;
}

QLabel* passive(QLabel* label) {
    label->setAttribute(Qt::WA_TransparentForMouseEvents);  // clicks go to the row
    return label;
}

}  // namespace

CommandPalette::CommandPalette(QWidget* parent) : QFrame(parent) {
    setObjectName("commandPalette");
    setFocusPolicy(Qt::NoFocus);  // the search box keeps the keyboard
    hide();

    scroll_ = new QScrollArea(this);
    scroll_->setObjectName("paletteScroll");
    scroll_->setWidgetResizable(true);
    scroll_->setFrameShape(QFrame::NoFrame);
    scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll_->setFocusPolicy(Qt::NoFocus);
    rowsHost_ = new QWidget;
    rowsHost_->setObjectName("paletteRows");
    rows_ = new QVBoxLayout(rowsHost_);
    rows_->setContentsMargins(6, 6, 6, 6);
    rows_->setSpacing(2);
    scroll_->setWidget(rowsHost_);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(scroll_);

    auto* fade = new QGraphicsOpacityEffect(this);
    fade->setOpacity(1.0);
    setGraphicsEffect(fade);
    opening_ = new QVariantAnimation(this);
    opening_->setStartValue(0.0);
    opening_->setEndValue(1.0);
    opening_->setDuration(motion::kFast);
    opening_->setEasingCurve(motion::easing());
    connect(opening_, &QVariantAnimation::valueChanged, this, [this, fade](const QVariant& value) {
        const qreal t = value.toReal();
        fade->setOpacity(t);
        move(restingTopLeft_.x(), restingTopLeft_.y() - static_cast<int>((1.0 - t) * kDrop));
    });
}

void CommandPalette::removeRows() {
    // Hidden at once, deleted later: a row may still be handling its own click.
    while (QLayoutItem* item = rows_->takeAt(0)) {
        if (QWidget* widget = item->widget()) {
            widget->hide();
            widget->deleteLater();
        }
        delete item;
    }
    buttons_.clear();
    entries_.clear();
    current_ = -1;
}

void CommandPalette::showEntries(std::vector<PaletteEntry> entries, const QString& emptyText) {
    removeRows();
    entries_ = std::move(entries);

    QString section;
    bool first = true;
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        const PaletteEntry& entry = entries_[i];
        const QString group = !entry.group.isEmpty()                    ? entry.group
                              : entry.kind == PaletteEntry::Kind::Item ? QString(Text::tr("Credentials"))
                                                                       : QString(Text::tr("Actions"));
        if (first || group != section) {  // a heading over each group
            auto* heading = new QLabel(group, rowsHost_);
            heading->setObjectName("paletteHeading");
            rows_->addWidget(heading);
            heading->show();  // added to a showing palette: not shown by itself
            section = group;
            first = false;
        }
        auto* row = new QPushButton(rowsHost_);
        row->setObjectName("paletteRow");
        row->setFocusPolicy(Qt::NoFocus);
        row->setCursor(Qt::PointingHandCursor);
        const bool twoLines = entry.kind == PaletteEntry::Kind::Item ? !entry.detail.isEmpty() || !entry.note.isEmpty()
                                                                     : !entry.subtitle.isEmpty();
        row->setMinimumHeight(twoLines ? 50 : 40);
        auto* line = new QHBoxLayout(row);
        line->setContentsMargins(8, 4, 10, 4);
        line->setSpacing(10);

        auto* picture = passive(new QLabel(row));
        picture->setFixedSize(kIconBox, kIconBox);
        picture->setAlignment(Qt::AlignCenter);
        if (entry.kind == PaletteEntry::Kind::Item) {
            picture->setPixmap(entryIconPixmap(entry.title, entry.website, kIconBox, devicePixelRatioF()));
        } else {
            picture->setObjectName("paletteIcon");
            picture->setPixmap(iconPixmap(entry.icon, QColor(palette::kColorSky), 16));
        }
        line->addWidget(picture);

        auto* texts = new QVBoxLayout;
        texts->setSpacing(1);
        auto* title = passive(new QLabel(row));
        title->setObjectName("paletteTitle");
        title->setTextFormat(Qt::RichText);
        title->setText(markedTitle(entry.title, entry.marks));
        title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);  // long titles are clipped
        texts->addWidget(title);
        if (entry.kind == PaletteEntry::Kind::Item && (!entry.detail.isEmpty() || !entry.note.isEmpty())) {
            QString second = entry.detail;
            if (!entry.note.isEmpty()) {
                second += (second.isEmpty() ? QString() : QStringLiteral("  ·  ")) + entry.note;
            }
            auto* detail = passive(new QLabel(second, row));
            detail->setObjectName("paletteDetail");
            detail->setTextFormat(Qt::PlainText);
            detail->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            texts->addWidget(detail);
        } else if (entry.kind == PaletteEntry::Kind::Action && !entry.subtitle.isEmpty()) {
            auto* detail = passive(new QLabel(entry.subtitle, row));
            detail->setObjectName("paletteDetail");
            detail->setTextFormat(Qt::PlainText);
            detail->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            texts->addWidget(detail);
        }
        line->addLayout(texts, 1);
        if (entry.kind == PaletteEntry::Kind::Action && !entry.detail.isEmpty()) {
            auto* hint = passive(new QLabel(entry.detail, row));
            hint->setObjectName("keycap");
            line->addWidget(hint);
        }
        const int index = static_cast<int>(i);
        connect(row, &QPushButton::clicked, this, [this, index] { choose(index); });
        rows_->addWidget(row);
        row->show();
        buttons_.append(row);
    }
    if (entries_.empty()) {
        auto* empty = new QLabel(emptyText, rowsHost_);
        empty->setObjectName("paletteEmpty");
        empty->setAlignment(Qt::AlignCenter);
        empty->setMinimumHeight(56);
        rows_->addWidget(empty);
        empty->show();
    }
    setCurrent(entries_.empty() ? -1 : 0);

    // Measure after laying the new rows out (sizeHint is stale until the layout has run).
    rows_->invalidate();
    rows_->activate();
    const int height = std::min(kMaxHeight, rows_->sizeHint().height() + 2);
    resize(width(), height);
    if (isHidden()) {
        move(restingTopLeft_);
        raise();
        show();
        if (motion::enabled()) {
            opening_->start();
        }
    } else {
        raise();
    }
}

void CommandPalette::place(const QPoint& topLeft, int width) {
    restingTopLeft_ = topLeft;
    if (opening_->state() != QAbstractAnimation::Running) {
        move(topLeft);
    }
    resize(width, height());
}

void CommandPalette::close() {
    opening_->stop();
    if (auto* fade = qobject_cast<QGraphicsOpacityEffect*>(graphicsEffect())) {
        fade->setOpacity(1.0);
    }
    hide();
    removeRows();  // nothing from the vault stays in hidden widgets
}

void CommandPalette::setCurrent(int index) {
    if (current_ >= 0 && current_ < buttons_.size()) {
        buttons_[current_]->setProperty("current", false);
        buttons_[current_]->style()->unpolish(buttons_[current_]);
        buttons_[current_]->style()->polish(buttons_[current_]);
    }
    current_ = index;
    if (current_ >= 0 && current_ < buttons_.size()) {
        QPushButton* row = buttons_[current_];
        row->setProperty("current", true);
        row->style()->unpolish(row);
        row->style()->polish(row);
        scroll_->ensureWidgetVisible(row, 0, 6);
    }
}

void CommandPalette::choose(int index) {
    if (index < 0 || index >= static_cast<int>(entries_.size())) {
        return;
    }
    // Copy what to do before closing: closing deletes the rows (and this entry list).
    std::function<void()> run = entries_[static_cast<std::size_t>(index)].run;
    close();
    emit closeRequested();
    // Run after the click has finished, so nothing still uses the rows being deleted.
    QTimer::singleShot(0, this, [run] {
        if (run) {
            run();
        }
    });
}

bool CommandPalette::handleKey(QKeyEvent* event) {
    if (isHidden()) {
        return false;
    }
    const int count = static_cast<int>(buttons_.size());
    switch (event->key()) {
    case Qt::Key_Down:
        if (count > 0) {
            setCurrent(std::min(current_ + 1, count - 1));
        }
        return true;
    case Qt::Key_Up:
        if (count > 0) {
            setCurrent(std::max(current_ - 1, 0));
        }
        return true;
    case Qt::Key_PageDown:
        if (count > 0) {
            setCurrent(std::min(current_ + 5, count - 1));
        }
        return true;
    case Qt::Key_PageUp:
        if (count > 0) {
            setCurrent(std::max(current_ - 5, 0));
        }
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        choose(current_);
        return true;
    case Qt::Key_Escape:
        close();
        emit closeRequested();
        return true;
    default:
        return false;
    }
}

}  // namespace vault::ui
