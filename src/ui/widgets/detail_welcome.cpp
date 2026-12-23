#include "ui/widgets/detail_welcome.h"
#include "ui/text.h"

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
#include "ui/widgets/elided_label.h"
#include "ui/widgets/entry_icon_label.h"
#include "ui/widgets/flow_box.h"

namespace vault::ui {

namespace {

constexpr int kGlowSide = 132;  // the glowing circle behind the shield
constexpr int kShieldSide = 52;
constexpr int kRowMonogram = 28;     // the letter tile in a "recently" row
constexpr int kTwoColumnsFrom = 360; // content width (px) from which the sections sit side by side
constexpr int kRefreshMs = 30'000;   // how often "5 min ago" is brought up to date while shown
constexpr int kPillHeight = 26;      // a tag pill; its corner radius in the stylesheet is half of this
constexpr int kTagChars = 16;        // a longer tag name ends in "..." (the full name shows on hover)
// Every section's body is this tall, whatever it holds: three "recently" rows. So the four
// sections are always the same shape, and a long tag list can't push the others around.
constexpr int kSectionBody = 3 * (kRowMonogram + 14) + 2 * 2;
constexpr int kTagLines = (kSectionBody + 6) / (kPillHeight + 6);  // tag lines that fit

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

// "[Ctrl+N] new credential": a key-cap and what it does.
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
    statsRow->addWidget(makeTile(items_, itemsCaption_, "credentials", stats_));
    statsRow->addWidget(makeTile(favorites_, favoritesCaption_, "favorites", stats_));
    statsRow->addWidget(makeTile(categories_, categoriesCaption_, "categories", stats_));
    statsRow->addStretch();

    auto* newItem = new QPushButton(Text::tr("New credential"), content_);
    newItem->setObjectName("primaryButton");
    newItem->setIcon(icon("plus", QColor(palette::kTextOnAccent), 16));
    newItem->setCursor(Qt::PointingHandCursor);
    search_ = new QPushButton(Text::tr("Search"), content_);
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
    tipsBox->add(makeTip(Text::tr("Ctrl+N"), Text::tr("new credential"), tipsBox));
    tipsBox->add(makeTip(Text::tr("Ctrl+F"), "search", tipsBox));
    tipsBox->add(makeTip(Text::tr("Ctrl+E"), "edit", tipsBox));
    tipsBox->add(makeTip("↑ ↓", "move", tipsBox));
    tipsBox->add(makeTip(Text::tr("Enter"), "open", tipsBox));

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
    heading_->setText(empty ? Text::tr("Nothing here yet") : Text::tr("Your vault at a glance"));
    text_->setText(empty ? Text::tr("Add your first credential to start filling your vault.")
                         : Text::tr("Pick a credential on the left to see its details."));
    stats_->setVisible(!empty);
    search_->setVisible(!empty);
    sectionsHost_->setVisible(!empty);
    items_->setText(QString::number(data.items));
    favorites_->setText(QString::number(data.favorites));
    categories_->setText(QString::number(data.categories));
    // The word under each big number (the number itself is shown above it).
    itemsCaption_->setText(Text::tr("credential(s)", "under a count", data.items));
    favoritesCaption_->setText(Text::tr("favorite(s)", "under a count", data.favorites));
    categoriesCaption_->setText(Text::tr("category(s)", "under a count", data.categories));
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
    sections_.push_back(makeSection("clock", Text::tr("Recently used"),
                                    makeItemList(data_.recentlyUsed, Text::tr("Credentials you copy, reveal or open appear here."))));
    sections_.push_back(makeSection("pencil", Text::tr("Recently changed"),
                                    makeItemList(data_.recentlyChanged, Text::tr("Nothing added or edited yet."))));
    sections_.push_back(makeSection("tag", Text::tr("Popular tags"), makeTagCloud()));
    sections_.push_back(makeSection("circle-exclamation-point", Text::tr("Needs attention"), makeAttention()));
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
    body->setFixedHeight(kSectionBody);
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
        layout->addStretch(1);
        return list;
    }
    for (const WelcomeItem& item : items) {
        auto* row = new QPushButton(list);
        row->setObjectName("welcomeRow");
        row->setCursor(Qt::PointingHandCursor);
        row->setToolTip(QString(Text::tr("Open \"%1\"")).arg(item.title));
        auto* monogram = new EntryIconLabel(kRowMonogram, row);
        monogram->setEntry(item.title, item.website);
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
    layout->addStretch(1);
    return list;
}

QWidget* DetailWelcome::makeTagCloud() {
    if (data_.topTags.isEmpty()) {
        auto* empty = new QLabel(Text::tr("Add tags to credentials to group them in new ways."));
        empty->setObjectName("welcomeEmpty");
        empty->setWordWrap(true);
        empty->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        return empty;
    }
    auto* cloud = new FlowBox(nullptr);
    for (const WelcomeTag& tag : data_.topTags) {
        const QString name = tag.tag.size() > kTagChars ? tag.tag.left(kTagChars - 1).trimmed() + QChar(0x2026) : tag.tag;
        auto* pill = new QPushButton(QString("%1  %2").arg(name).arg(tag.count));
        pill->setObjectName("welcomeTag");
        pill->setFixedHeight(kPillHeight);  // Qt drops a corner radius over half the height: keep them in step
        pill->setCursor(Qt::PointingHandCursor);
        pill->setToolTip(Text::tr("Show the %n credential(s) tagged \"%1\"", nullptr, tag.count).arg(tag.tag));
        const QString full = tag.tag;
        connect(pill, &QPushButton::clicked, this, [this, full] { emit tagRequested(full); });
        cloud->add(pill);
    }
    // More tags than fit: "+N more" at the end opens the Tags filter with all of them.
    auto* more = new QPushButton;
    more->setObjectName("welcomeTagMore");
    more->setFixedHeight(kPillHeight);
    more->setCursor(Qt::PointingHandCursor);
    more->setToolTip(Text::tr("See every tag"));
    connect(more, &QPushButton::clicked, this, &DetailWelcome::allTagsRequested);
    cloud->setMaxLines(kTagLines, more, [](QWidget* widget, int hidden) {
        static_cast<QPushButton*>(widget)->setText(QString(Text::tr("+%1 more")).arg(hidden));
    });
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
        QString many;  // "2 without a password"
        QString fine;  // when there are none
        Attention what;
    };
    const Line lines[] = {
        {data_.withoutPassword, "key-round", Text::tr("without a password"), Text::tr("All have a password"), Attention::WithoutPassword},
        {data_.withoutWebsite, "globe", Text::tr("without a website"), Text::tr("All have a website"), Attention::WithoutWebsite},
        {data_.uncategorized, "inbox", Text::tr("without a category"), Text::tr("All have a category"), Attention::Uncategorized},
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
            // All good: a blue check and the normal text colour. Not disabled (Qt would grey it
            // out), just not clickable, as there is nothing to show.
            iconLabel->setPixmap(iconPixmap("circle-check", QColor(palette::kColorPrimary), 16));
            text->setText(line.fine);
            row->setAttribute(Qt::WA_TransparentForMouseEvents);
            row->setFocusPolicy(Qt::NoFocus);
            row->setProperty("fine", true);
        } else {
            iconLabel->setPixmap(iconPixmap(line.iconName, QColor(palette::kWarning), 16));
            text->setText(QString("%1 %2").arg(line.count).arg(line.many));
            auto* chevron = new QLabel(row);
            chevron->setPixmap(iconPixmap("chevron-right", QColor(palette::kTextMuted), 14));
            chevron->setAttribute(Qt::WA_TransparentForMouseEvents);
            rowLayout->addWidget(chevron);
            row->setCursor(Qt::PointingHandCursor);
            row->setToolTip(QString(Text::tr("Show the %1 %2")).arg(credentialsCount(line.count)).arg(line.many));
            const Attention what = line.what;
            connect(row, &QPushButton::clicked, this, [this, what] { emit attentionRequested(what); });
        }
        iconLabel->setAttribute(Qt::WA_TransparentForMouseEvents);
        text->setAttribute(Qt::WA_TransparentForMouseEvents);
        layout->addWidget(row);
    }
    layout->addStretch(1);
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
