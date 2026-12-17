#include "ui/widgets/detail_welcome.h"

#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QRadialGradient>
#include <QResizeEvent>
#include <QScrollArea>
#include <QTimer>
#include <QVBoxLayout>

#include "ui/icons.h"
#include "ui/painting.h"
#include "ui/palette.h"

namespace vault::ui {

namespace {

constexpr int kGlowSide = 132;  // the glowing circle behind the shield
constexpr int kShieldSide = 52;
constexpr int kRowMonogram = 28;     // the letter tile in a "recently" row
constexpr int kTwoColumnsFrom = 360; // content width (px) from which the sections sit side by side
constexpr int kRefreshMs = 30'000;   // how often "5 min ago" is brought up to date while shown
constexpr int kPillHeight = 26;      // a tag pill; its corner radius in the stylesheet is half of this

// The shield on a soft cyan glow with a faint ring, painted (no image file). It stays still.
class GlowShield : public QWidget {
public:
    explicit GlowShield(QWidget* parent) : QWidget(parent) {
        setFixedSize(kGlowSide, kGlowSide);
        setAttribute(Qt::WA_TranslucentBackground);
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const QPointF centre = QRectF(rect()).center();
        const qreal radius = kGlowSide / 2.0;

        QColor inner(palette::kGlowCyan);
        inner.setAlphaF(0.30F);
        QColor middle(palette::kGlowBlue);
        middle.setAlphaF(0.12F);
        QColor outer(palette::kGlowBlue);
        outer.setAlphaF(0.0F);
        QRadialGradient glow(centre, radius);
        glow.setColorAt(0.0, inner);
        glow.setColorAt(0.55, middle);
        glow.setColorAt(1.0, outer);
        painter.setPen(Qt::NoPen);
        painter.setBrush(glow);
        painter.drawEllipse(centre, radius, radius);

        QColor ring(palette::kColorCyan);
        ring.setAlphaF(0.35F);
        painter.setPen(QPen(ring, 1.2));
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(centre, radius * 0.56, radius * 0.56);

        const QPixmap shield = iconPixmap("shield-check", QColor(palette::kColorCyan), kShieldSide);
        const QSizeF size = QSizeF(shield.size()) / shield.devicePixelRatio();
        painter.drawPixmap(QPointF(centre.x() - size.width() / 2, centre.y() - size.height() / 2), shield);
    }
};

// One tile: a big number over a small caption.
QFrame* makeTile(QLabel*& number, QLabel*& caption, const QString& captionText, QWidget* parent) {
    auto* tile = new QFrame(parent);
    tile->setObjectName("statTile");
    number = new QLabel("0", tile);
    number->setObjectName("statNumber");
    number->setAlignment(Qt::AlignCenter);
    caption = new QLabel(captionText, tile);
    caption->setObjectName("statCaption");
    caption->setAlignment(Qt::AlignCenter);
    auto* layout = new QVBoxLayout(tile);
    layout->setContentsMargins(10, 12, 10, 12);  // slim sides: three tiles fit a narrow panel
    layout->setSpacing(2);
    layout->addWidget(number);
    layout->addWidget(caption);
    tile->setMinimumWidth(84);
    return tile;
}

// "[Ctrl+N] new item": a key-cap and what it does.
QWidget* makeTip(const QString& keys, const QString& what, QWidget* parent) {
    auto* tip = new QWidget(parent);
    auto* cap = new QLabel(keys, tip);
    cap->setObjectName("keycap");
    auto* text = new QLabel(what, tip);
    text->setObjectName("hint");
    auto* layout = new QHBoxLayout(tip);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);
    layout->addWidget(cap);
    layout->addWidget(text);
    return tip;
}

QHBoxLayout* centredRow(int spacing) {
    auto* row = new QHBoxLayout;
    row->setSpacing(spacing);
    row->addStretch();
    return row;
}

// A one-line label that ends in "..." when it does not fit, with the full text as a tooltip.
class ElidedLabel : public QLabel {
public:
    ElidedLabel(const QString& text, QWidget* parent) : QLabel(text, parent) {
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    }
    QSize minimumSizeHint() const override { return QSize(24, QLabel::minimumSizeHint().height()); }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setPen(palette().color(foregroundRole()));
        painter.setFont(font());
        const QString shown = fontMetrics().elidedText(text(), Qt::ElideRight, contentsRect().width());
        painter.drawText(contentsRect(), Qt::AlignLeft | Qt::AlignVCenter, shown);
        setToolTip(shown == text() ? QString() : text());
    }
};

// Lays its children out left to right and wraps them, like words on a line.
class FlowBox : public QWidget {
public:
    // `gap`: px between children, across and down; `centred`: each line is centred.
    explicit FlowBox(QWidget* parent, int gap = 6, bool centred = false)
        : QWidget(parent), gap_(gap), centred_(centred) {}
    void add(QWidget* child) {
        child->setParent(this);
        children_.push_back(child);
    }

protected:
    void resizeEvent(QResizeEvent* event) override {
        QWidget::resizeEvent(event);
        int x = 0;
        int y = 0;
        int lineHeight = 0;
        QVector<QWidget*> line;  // the children on the current line, to centre it
        const auto finishLine = [&] {
            if (centred_ && !line.isEmpty()) {
                const int shift = std::max(0, (width() - (x - gap_)) / 2);
                for (QWidget* child : line) {
                    child->move(child->x() + shift, child->y());
                }
            }
            line.clear();
        };
        for (QWidget* child : children_) {
            const QSize size = child->sizeHint().expandedTo(child->minimumSize());  // a fixed height counts
            if (x > 0 && x + size.width() > width()) {
                finishLine();
                x = 0;
                y += lineHeight + gap_;
                lineHeight = 0;
            }
            child->setGeometry(x, y, std::min(size.width(), width()), size.height());
            line.push_back(child);
            x += size.width() + gap_;
            lineHeight = std::max(lineHeight, size.height());
        }
        finishLine();
        const int needed = y + lineHeight;
        if (minimumHeight() != needed) {
            setMinimumHeight(needed);  // asks the layout for room for every line
        }
    }

private:
    QVector<QWidget*> children_;
    int gap_;
    bool centred_;
};

}  // namespace

DetailWelcome::DetailWelcome(QWidget* parent) : QWidget(parent), refresh_(new QTimer(this)) {
    refresh_->setInterval(kRefreshMs);
    connect(refresh_, &QTimer::timeout, this, &DetailWelcome::refreshWanted);

    auto* scroll = new QScrollArea(this);
    scroll->setObjectName("detailScroll");
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    roundScrollCorners(scroll, QMargins(16, 0, 16, 0), 12);  // the tiles' and sections' corners
    content_ = new QWidget(scroll);
    scroll->setWidget(content_);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(scroll);

    auto* shield = new GlowShield(content_);

    heading_ = new QLabel(content_);
    heading_->setObjectName("welcomeTitle");
    heading_->setAlignment(Qt::AlignCenter);
    text_ = new QLabel(content_);
    text_->setObjectName("welcomeText");
    text_->setAlignment(Qt::AlignCenter);
    text_->setWordWrap(true);

    stats_ = new QWidget(content_);
    auto* statsRow = new QHBoxLayout(stats_);
    statsRow->setContentsMargins(0, 0, 0, 0);
    statsRow->setSpacing(10);
    statsRow->addStretch();
    statsRow->addWidget(makeTile(items_, itemsCaption_, "items", stats_));
    statsRow->addWidget(makeTile(favorites_, favoritesCaption_, "favorites", stats_));
    statsRow->addWidget(makeTile(categories_, categoriesCaption_, "categories", stats_));
    statsRow->addStretch();

    auto* newItem = new QPushButton("New item", content_);
    newItem->setObjectName("primaryButton");
    newItem->setIcon(icon("plus", QColor(palette::kTextPrimary), 16));
    newItem->setCursor(Qt::PointingHandCursor);
    search_ = new QPushButton("Search", content_);
    search_->setIcon(icon("search", QColor(palette::kTextSecondary), 16));
    search_->setCursor(Qt::PointingHandCursor);
    connect(newItem, &QPushButton::clicked, this, &DetailWelcome::newItemRequested);
    connect(search_, &QPushButton::clicked, this, &DetailWelcome::searchRequested);
    QHBoxLayout* buttons = centredRow(10);
    buttons->addWidget(newItem);
    buttons->addWidget(search_);
    buttons->addStretch();

    sectionsHost_ = new QWidget(content_);
    sectionsGrid_ = new QGridLayout(sectionsHost_);
    sectionsGrid_->setContentsMargins(0, 0, 0, 0);
    sectionsGrid_->setHorizontalSpacing(12);
    sectionsGrid_->setVerticalSpacing(12);

    // The keyboard tips wrap onto more lines in a narrow panel (a fixed row held it too wide).
    auto* tipsBox = new FlowBox(content_, 14, true);
    tips_ = tipsBox;
    tipsBox->add(makeTip("Ctrl+N", "new item", tipsBox));
    tipsBox->add(makeTip("Ctrl+F", "search", tipsBox));
    tipsBox->add(makeTip("Ctrl+E", "edit", tipsBox));
    tipsBox->add(makeTip("↑ ↓", "move", tipsBox));
    tipsBox->add(makeTip("Enter", "open", tipsBox));

    auto* layout = new QVBoxLayout(content_);
    layout->setContentsMargins(16, 16, 16, 24);  // must fit the narrowest panel (no sideways scrolling)
    layout->setSpacing(0);
    layout->addStretch(1);
    layout->addWidget(shield, 0, Qt::AlignHCenter);
    layout->addSpacing(6);
    layout->addWidget(heading_);
    layout->addSpacing(6);
    layout->addWidget(text_);
    layout->addSpacing(18);
    layout->addWidget(stats_);
    layout->addSpacing(18);
    layout->addLayout(buttons);
    layout->addSpacing(22);
    layout->addWidget(sectionsHost_);
    layout->addSpacing(22);
    layout->addWidget(tips_);
    layout->addStretch(1);

    data_.items = 1;  // forces the first setData to fill everything in
    setData(WelcomeData{});
}

void DetailWelcome::setData(const WelcomeData& data) {
    if (data == data_) {
        return;  // nothing changed: keep the widgets (and whatever the mouse is over)
    }
    data_ = data;
    const bool empty = data.items == 0;
    heading_->setText(empty ? "Nothing here yet" : "Your vault at a glance");
    text_->setText(empty ? "Add your first item to start filling your vault."
                         : "Pick an item on the left to see its details.");
    stats_->setVisible(!empty);
    search_->setVisible(!empty);
    sectionsHost_->setVisible(!empty);
    items_->setText(QString::number(data.items));
    favorites_->setText(QString::number(data.favorites));
    categories_->setText(QString::number(data.categories));
    itemsCaption_->setText(data.items == 1 ? "item" : "items");
    favoritesCaption_->setText(data.favorites == 1 ? "favorite" : "favorites");
    categoriesCaption_->setText(data.categories == 1 ? "category" : "categories");
    rebuildSections();
}

void DetailWelcome::clear() {
    setData(WelcomeData{});
}

void DetailWelcome::rebuildSections() {
    // The old sections may be handling the very click that led here (a row opening its item),
    // so they are hidden now and deleted only once that click is over.
    for (QWidget* section : sections_) {
        sectionsGrid_->removeWidget(section);
        section->hide();
        section->deleteLater();
    }
    sections_.clear();
    columns_ = 0;
    if (data_.items == 0) {
        return;
    }
    sections_.push_back(makeSection("clock", "Recently used",
                                    makeItemList(data_.recentlyUsed, "Items you copy, reveal or open appear here.")));
    sections_.push_back(makeSection("pencil", "Recently changed",
                                    makeItemList(data_.recentlyChanged, "Nothing added or edited yet.")));
    sections_.push_back(makeSection("tag", "Popular tags", makeTagCloud()));
    sections_.push_back(makeSection("circle-exclamation-point", "Needs attention", makeAttention()));
    placeSections();
}

void DetailWelcome::placeSections() {
    // The panel's own width, minus the side margins and room for a scrollbar: known as soon as
    // the panel is laid out, even before the scroll area inside has caught up.
    const int available = width() - 48 - 14;
    const int columns = available >= kTwoColumnsFrom ? 2 : 1;
    if (columns == columns_ || sections_.isEmpty()) {
        return;
    }
    columns_ = columns;
    for (QWidget* section : sections_) {
        sectionsGrid_->removeWidget(section);
    }
    for (int i = 0; i < sections_.size(); ++i) {
        sectionsGrid_->addWidget(sections_[i], i / columns, i % columns, Qt::AlignTop);
    }
    for (int c = 0; c < 2; ++c) {
        sectionsGrid_->setColumnStretch(c, c < columns ? 1 : 0);
    }
}

QWidget* DetailWelcome::makeSection(const QString& iconName, const QString& title, QWidget* body) {
    auto* section = new QFrame(sectionsHost_);
    section->setObjectName("welcomeSection");
    auto* iconLabel = new QLabel(section);
    iconLabel->setPixmap(iconPixmap(iconName, QColor(palette::kColorSky), 15));
    auto* titleLabel = new QLabel(title, section);
    titleLabel->setObjectName("welcomeSectionTitle");
    auto* header = new QHBoxLayout;
    header->setSpacing(8);
    header->addWidget(iconLabel);
    header->addWidget(titleLabel);
    header->addStretch();
    body->setParent(section);
    auto* layout = new QVBoxLayout(section);
    layout->setContentsMargins(12, 10, 12, 12);
    layout->setSpacing(8);
    layout->addLayout(header);
    layout->addWidget(body);
    return section;
}

QWidget* DetailWelcome::makeItemList(const QVector<WelcomeItem>& items, const QString& emptyText) {
    auto* list = new QWidget;
    auto* layout = new QVBoxLayout(list);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(2);
    if (items.isEmpty()) {
        auto* empty = new QLabel(emptyText, list);
        empty->setObjectName("welcomeEmpty");
        empty->setWordWrap(true);
        layout->addWidget(empty);
        return list;
    }
    for (const WelcomeItem& item : items) {
        auto* row = new QPushButton(list);
        row->setObjectName("welcomeRow");
        row->setCursor(Qt::PointingHandCursor);
        row->setToolTip(QString("Open \"%1\"").arg(item.title));
        auto* monogram = new QLabel(row);
        monogram->setPixmap(monogramPixmap(item.title, kRowMonogram, devicePixelRatioF()));
        monogram->setFixedSize(kRowMonogram, kRowMonogram);
        auto* title = new ElidedLabel(item.title, row);
        title->setObjectName("welcomeRowTitle");
        auto* detail = new ElidedLabel(item.detail, row);
        detail->setObjectName("welcomeRowDetail");
        auto* texts = new QVBoxLayout;
        texts->setSpacing(0);
        texts->addWidget(title);
        texts->addWidget(detail);
        auto* rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(6, 5, 6, 5);
        rowLayout->setSpacing(10);
        rowLayout->addWidget(monogram);
        rowLayout->addLayout(texts, 1);
        for (QWidget* part : {static_cast<QWidget*>(monogram), static_cast<QWidget*>(title), static_cast<QWidget*>(detail)}) {
            part->setAttribute(Qt::WA_TransparentForMouseEvents);  // the row takes the click
        }
        row->setMinimumHeight(kRowMonogram + 14);
        const qint64 id = item.id;  // a copy: the row may be gone by the time the signal is handled
        connect(row, &QPushButton::clicked, this, [this, id] { emit itemRequested(id); });
        layout->addWidget(row);
    }
    return list;
}

QWidget* DetailWelcome::makeTagCloud() {
    if (data_.topTags.isEmpty()) {
        auto* empty = new QLabel("Add tags to items to group them in new ways.");
        empty->setObjectName("welcomeEmpty");
        empty->setWordWrap(true);
        return empty;
    }
    auto* cloud = new FlowBox(nullptr);
    for (const WelcomeTag& tag : data_.topTags) {
        auto* pill = new QPushButton(QString("%1  %2").arg(tag.tag).arg(tag.count));
        pill->setObjectName("welcomeTag");
        pill->setFixedHeight(kPillHeight);  // Qt drops a corner radius over half the height: keep them in step
        pill->setCursor(Qt::PointingHandCursor);
        pill->setToolTip(QString("Show the %1 %2 tagged \"%3\"")
                             .arg(tag.count)
                             .arg(tag.count == 1 ? "item" : "items")
                             .arg(tag.tag));
        const QString name = tag.tag;
        connect(pill, &QPushButton::clicked, this, [this, name] { emit tagRequested(name); });
        cloud->add(pill);
    }
    return cloud;
}

QWidget* DetailWelcome::makeAttention() {
    auto* box = new QWidget;
    auto* layout = new QVBoxLayout(box);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(2);
    struct Line {
        std::size_t count;
        const char* iconName;
        const char* many;  // "2 without a password"
        const char* fine;  // when there are none
        Attention what;
    };
    const Line lines[] = {
        {data_.withoutPassword, "key-round", "without a password", "All have a password", Attention::WithoutPassword},
        {data_.withoutWebsite, "globe", "without a website", "All have a website", Attention::WithoutWebsite},
        {data_.uncategorized, "inbox", "without a category", "All have a category", Attention::Uncategorized},
    };
    for (const Line& line : lines) {
        auto* row = new QPushButton(box);
        row->setObjectName("attentionRow");
        row->setMinimumHeight(30);
        auto* iconLabel = new QLabel(row);
        auto* text = new ElidedLabel(QString(), row);
        text->setObjectName("attentionText");
        auto* rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(6, 6, 6, 6);
        rowLayout->setSpacing(10);
        rowLayout->addWidget(iconLabel);
        rowLayout->addWidget(text, 1);
        if (line.count == 0) {
            iconLabel->setPixmap(iconPixmap("circle-check", QColor(palette::kSuccess), 16));
            text->setText(line.fine);
            row->setEnabled(false);  // nothing to show
            row->setProperty("fine", true);
        } else {
            iconLabel->setPixmap(iconPixmap(line.iconName, QColor(palette::kWarning), 16));
            text->setText(QString("%1 %2").arg(line.count).arg(line.many));
            auto* chevron = new QLabel(row);
            chevron->setPixmap(iconPixmap("chevron-right", QColor(palette::kTextMuted), 14));
            chevron->setAttribute(Qt::WA_TransparentForMouseEvents);
            rowLayout->addWidget(chevron);
            row->setCursor(Qt::PointingHandCursor);
            row->setToolTip(QString("Show the %1 %2 %3").arg(line.count).arg(line.count == 1 ? "item" : "items").arg(line.many));
            const Attention what = line.what;
            connect(row, &QPushButton::clicked, this, [this, what] { emit attentionRequested(what); });
        }
        iconLabel->setAttribute(Qt::WA_TransparentForMouseEvents);
        text->setAttribute(Qt::WA_TransparentForMouseEvents);
        layout->addWidget(row);
    }
    return box;
}

void DetailWelcome::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    refresh_->start();
    QTimer::singleShot(0, this, &DetailWelcome::refreshWanted);  // times may be old: fresh ones
}

void DetailWelcome::hideEvent(QHideEvent* event) {
    refresh_->stop();
    QWidget::hideEvent(event);
}

void DetailWelcome::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    QTimer::singleShot(0, this, &DetailWelcome::placeSections);  // after the scroll area has its width
}

}  // namespace vault::ui
