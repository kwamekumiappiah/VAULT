#include "ui/widgets/sidebar.h"
#include "ui/text.h"

#include <QApplication>
#include <QButtonGroup>
#include <QCursor>
#include <QDrag>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QPointer>
#include <QDropEvent>
#include <QGraphicsOpacityEffect>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QPropertyAnimation>
#include <QTransform>
#include <QVariantAnimation>
#include <QColor>
#include <QEvent>
#include <QFocusEvent>
#include <QFontMetrics>
#include <QFile>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QStyle>
#include <QTime>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include <cstdlib>
#include <utility>

#include "ui/icons.h"
#include "ui/layout_metrics.h"
#include "ui/glass.h"
#include "ui/motion.h"
#include "ui/palette.h"
#include "ui/theme.h"
#include "ui/widgets/row_layout.h"
#include "ui/widgets/status_card.h"

namespace vault::ui {

namespace {

constexpr int kWidth = 290;
constexpr int kGutter = 16;
const char* const kCategoryMime = "application/x-vault-category-id";  // what a dragged category carries
constexpr int kDragScrollZone = 28;  // px from the list's top/bottom edge that scrolls it during a drag  // the scrollbar lane on the right; same width as every VAULT scrollbar
constexpr int kRowHeight = 40;
constexpr int kIconSize = 18;
constexpr int kCategoryIndent = 20;
constexpr int kBadgeHeight = 24;

// Re-applies the stylesheet after a property change (stylesheets read properties once).
void repolish(QWidget* widget) {
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
}

// Lucide icon for a category, falling back to "folder" for unknown names.
QString categoryIcon(const std::string& name) {
    const QString icon = QString::fromStdString(name);
    return QFile::exists(":/icons/" + icon + ".svg") ? icon : QString("folder");
}

}  // namespace

// The sidebar's single visible scrollbar. It lives in a lane on the sidebar's right edge that
// the rows always leave free, so the rows never get narrower when scrolling becomes needed.
// It mirrors one scroll area at a time (whose own scrollbar stays hidden): the category list
// normally, or the whole column when the window is too short for even that.
class GutterScrollBar : public QScrollBar {
public:
    explicit GutterScrollBar(QWidget* sidebar) : QScrollBar(Qt::Vertical, sidebar) {
        connect(this, &QScrollBar::valueChanged, this, [this](int value) {
            if (source_ != nullptr) {
                source_->setValue(value);  // dragging this bar scrolls the area
            }
        });
        hide();
    }

    void follow(QScrollArea* area) {
        if (area != area_) {
            disconnect(rangeLink_);
            disconnect(valueLink_);
            area_ = area;
            source_ = area->verticalScrollBar();
            rangeLink_ = connect(source_, &QScrollBar::rangeChanged, this, [this] { sync(); });
            valueLink_ = connect(source_, &QScrollBar::valueChanged, this, [this](int value) {
                if (this->value() != value) {
                    setValue(value);  // wheel / arrow keys on the area move this bar
                }
            });
        }
        sync();
    }

    void sync() {
        if (area_ == nullptr) {
            return;
        }
        setRange(source_->minimum(), source_->maximum());
        setPageStep(source_->pageStep());
        setSingleStep(source_->singleStep());
        setValue(source_->value());
        QWidget* sidebar = parentWidget();
        const QPoint top = area_->mapTo(sidebar, QPoint(0, 0));
        setGeometry(sidebar->width() - kGutter, top.y(), kGutter, area_->height());
        setVisible(source_->maximum() > 0 && area_->isVisible());
        raise();
    }

private:
    QScrollArea* area_ = nullptr;
    QScrollBar* source_ = nullptr;
    QMetaObject::Connection rangeLink_;
    QMetaObject::Connection valueLink_;
};

// Holds the category section. Normally exactly as tall as its content. While the section
// folds or unfolds, its own height is animated but the content keeps its full height and is
// clipped at the bottom, so the rows slide out of view instead of squashing together.
class FoldBox : public QWidget {
public:
    explicit FoldBox(QWidget* parent) : QWidget(parent), content_(new QWidget(this)) {
        content_->installEventFilter(this);
    }

    QWidget* content() const { return content_; }

    // Keep the content this tall whatever the box's height (-1: just fill the box).
    void freeze(int contentHeight) {
        frozenHeight_ = contentHeight;
        placeContent();
    }

    QSize sizeHint() const override { return content_->sizeHint(); }
    QSize minimumSizeHint() const override { return content_->minimumSizeHint(); }

protected:
    void resizeEvent(QResizeEvent* event) override {
        QWidget::resizeEvent(event);
        placeContent();
    }

    bool eventFilter(QObject* watched, QEvent* event) override {
        if (watched == content_ && event->type() == QEvent::LayoutRequest) {
            updateGeometry();  // the content's size limits changed: tell our own parent layout
        }
        return QWidget::eventFilter(watched, event);
    }

private:
    void placeContent() { content_->setGeometry(0, 0, width(), frozenHeight_ >= 0 ? frozenHeight_ : height()); }

    QWidget* content_;
    int frozenHeight_ = -1;
};

// One sidebar row: icon, label, and an optional count badge on the right.
// Checkable: the checked row is the selected filter.
class NavItem : public QPushButton {
public:
    NavItem(const QString& iconName, const QString& text, int indent, QWidget* parent)
        : QPushButton(parent), iconName_(iconName), fullText_(text) {
        setObjectName("navItem");
        setCheckable(true);
        setFixedHeight(kRowHeight);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);  // clicking or Tab focuses it, so F2 / Delete reach it

        const RowParts row = buildRow(this, text, 12 + indent);
        layout_ = row.layout;
        icon_ = row.icon;
        text_ = row.text;
        text_->setObjectName("navText");
        // The name takes the room that's left and ends in "…" if it doesn't fit; the full
        // name then shows in a tooltip. (Ignored: don't insist on the whole text's width.)
        text_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        layout_->setStretchFactor(text_, 1);
        text_->installEventFilter(this);  // re-fit the name whenever its space changes

        badge_ = new QLabel(this);
        badge_->setObjectName("countBadge");
        badge_->setAlignment(Qt::AlignCenter);
        badge_->setFixedHeight(kBadgeHeight);  // a small pill, not the full row height
        badge_->setAttribute(Qt::WA_TransparentForMouseEvents);
        badge_->hide();
        row.layout->addWidget(badge_, 0, Qt::AlignVCenter);  // without this, a layout stretches it to the row's height

        connect(this, &QPushButton::toggled, this, [this] { refresh(); });
        refresh();
    }

    void setCount(std::size_t count) {
        badge_->setText(QString::number(count));
        hasCount_ = true;
        updateHoverParts();
    }

    bool eventFilter(QObject* watched, QEvent* event) override {
        if (watched == text_ && (event->type() == QEvent::Resize || event->type() == QEvent::FontChange
                                 || event->type() == QEvent::StyleChange)) {
            fitText();
        }
        return QPushButton::eventFilter(watched, event);
    }

    // While this row's menu is open: keep the "⋯" button showing and the row highlighted
    // (the mouse has left the row for the menu, which would otherwise bring the count back).
    void setMenuOpen(bool open) {
        menuOpen_ = open;
        setProperty("menuOpen", open);
        style()->unpolish(this);  // re-apply the stylesheet for the new property
        style()->polish(this);
        updateHoverParts();
    }

    void clearCount() {
        badge_->clear();
        hasCount_ = false;
        updateHoverParts();
    }

    // Adds a "⋯" button that appears (in place of the count) while the row is hovered or
    // focused. Returns it so the sidebar can open the row's menu from it.
    QToolButton* addMenuButton(const QString& tooltip) {
        menuButton_ = new QToolButton(this);
        menuButton_->setObjectName("rowMenuButton");
        menuButton_->setIcon(vault::ui::icon("ellipsis", QColor(palette::kTextPrimary), 16));
        menuButton_->setIconSize(QSize(16, 16));
        menuButton_->setFixedSize(26, 22);
        menuButton_->setToolTip(tooltip);
        menuButton_->setCursor(Qt::PointingHandCursor);
        menuButton_->setFocusPolicy(Qt::NoFocus);  // the row keeps the keyboard focus
        layout_->addWidget(menuButton_, 0, Qt::AlignVCenter);
        refresh();  // the row may already be selected
        updateHoverParts();
        return menuButton_;
    }

protected:
    bool event(QEvent* event) override {
        switch (event->type()) {
        case QEvent::Enter: hovered_ = true; break;
        case QEvent::Leave: hovered_ = false; break;
        case QEvent::FocusIn:
            // Only keyboard focus (Tab, arrows) shows the menu button; a click shouldn't hide the count.
            focused_ = static_cast<QFocusEvent*>(event)->reason() != Qt::MouseFocusReason;
            break;
        case QEvent::FocusOut: focused_ = false; break;
        default: break;
        }
        const bool result = QPushButton::event(event);
        if (event->type() == QEvent::Enter || event->type() == QEvent::Leave
            || event->type() == QEvent::FocusIn || event->type() == QEvent::FocusOut) {
            updateHoverParts();
        }
        return result;
    }

    void changeEvent(QEvent* event) override {
        QPushButton::changeEvent(event);
        if (event->type() == QEvent::EnabledChange) {
            refresh();
        }
    }

private:
    // Colours follow the state: selected = primary accent, normal = secondary, disabled = greyed.
    void refresh() {
        const char* colour = !isEnabled() ? palette::kTextDisabled
                           : isChecked()  ? palette::kColorPrimary
                                          : palette::kTextSecondary;
        icon_->setPixmap(iconPixmap(iconName_, QColor(colour), kIconSize));
        for (QLabel* label : {text_, badge_}) {
            label->setProperty("active", isChecked());
            repolish(label);
        }
        if (menuButton_ != nullptr) {  // "⋯" needs its own hover colour on the blue row
            menuButton_->setProperty("active", isChecked());
            repolish(menuButton_);
        }
    }

    // While hovered or focused, a row with a menu shows "⋯" instead of its count.
    void fitText() {
        const QFontMetrics metrics(text_->font());
        const QString shown = metrics.elidedText(fullText_, Qt::ElideRight, text_->width());
        if (text_->text() != shown) {
            text_->setText(shown);
        }
        setToolTip(shown != fullText_ ? fullText_ : QString());  // full name when it's cut short
    }

    void updateHoverParts() {
        const bool showMenu = menuButton_ != nullptr && (hovered_ || focused_ || menuOpen_);
        if (menuButton_ != nullptr) {
            menuButton_->setVisible(showMenu);
        }
        badge_->setVisible(hasCount_ && !showMenu);
    }

    QString iconName_;
    QHBoxLayout* layout_ = nullptr;
    QLabel* icon_ = nullptr;
    QLabel* text_ = nullptr;
    QLabel* badge_ = nullptr;
    QToolButton* menuButton_ = nullptr;
    bool hasCount_ = false;
    bool menuOpen_ = false;
    QString fullText_;  // the whole name; text_ may show a shortened one
    bool hovered_ = false;
    bool focused_ = false;
};

Sidebar::Sidebar(QWidget* parent) : QWidget(parent) {
    setObjectName("sidebarPanel");
    setFixedWidth(kWidth);
    makeGlass(this);  // a see-through glass card

    // --- Logo ---
    header_ = new QWidget(this);
    auto* logo = new QLabel(header_);
    logo->setPixmap(iconPixmap("shield", QColor(palette::kColorPrimary), 48));
    logo->setAlignment(Qt::AlignCenter);
    auto* wordmark = new QLabel("VAULT", header_);
    wordmark->setFont(wordmarkFont(26));
    wordmark->setAlignment(Qt::AlignCenter);
    auto* tagline = new QLabel(Text::tr("Password Manager"), header_);
    tagline->setObjectName("subtitle");
    tagline->setAlignment(Qt::AlignCenter);

    // --- Navigation ---
    // Only the category rows scroll (categoryScroll_). Everything else keeps its place,
    // so "Create new category" and the pages below always stay just above the status card.
    // As a safety net, the whole column scrolls if the window is too short for even that.
    auto* content = new QWidget;
    content->setObjectName("navContent");
    auto* nav = new QVBoxLayout(content);
    navLayout_ = nav;
    nav->setContentsMargins(0, 0, kGutter, 0);  // the scrollbar lane stays free, scrolling or not
    nav->setSpacing(2);

    // "Vault": highlighted while you are in the vault (any filter); clicking it shows All Items.
    auto* vaultPage = new QPushButton(content);
    vaultPage_ = vaultPage;
    vaultPage->setProperty("current", true);
    vaultPage->setCursor(Qt::PointingHandCursor);
    connect(vaultPage, &QPushButton::clicked, this, [this] { choose({SidebarSelection::Kind::AllItems, 0}); });
    vaultPage->setObjectName("navPage");
    vaultPage->setFixedHeight(44);
    vaultPage->setFocusPolicy(Qt::NoFocus);
    const RowParts vaultRow = buildRow(vaultPage, Text::tr("Vault"));
    vaultRow.icon->setPixmap(iconPixmap("house", QColor(palette::kTextOnAccent), kIconSize));
    vaultRow.icon->setObjectName("navPageIcon");
    vaultRow.text->setObjectName("navPageText");
    vaultRow.text->setProperty("current", true);  // white on the blue pill (in both themes)
    nav->addWidget(vaultPage);
    nav->addSpacing(8);

    // Filters: exactly one is selected (QButtonGroup makes checkable buttons exclusive).
    filters_ = new QButtonGroup(this);
    filters_->setExclusive(true);

    allItems_ = new NavItem("list", Text::tr("All Credentials"), 0, content);
    favorites_ = new NavItem("star", Text::tr("Favorites"), 0, content);
    filters_->addButton(allItems_);
    filters_->addButton(favorites_);
    nav->addWidget(allItems_);
    nav->addWidget(favorites_);

    // "Categories" heading: click to collapse or expand.
    auto* header = new QPushButton(content);
    header->setObjectName("navHeader");
    header->setFixedHeight(kRowHeight);
    header->setCursor(Qt::PointingHandCursor);
    header->setFocusPolicy(Qt::TabFocus);
    const RowParts headerRow = buildRow(header, Text::tr("Categories"));
    headerRow.icon->setPixmap(iconPixmap("layers", QColor(palette::kTextSecondary), kIconSize));
    headerRow.text->setObjectName("navText");
    chevron_ = new QLabel(header);
    chevron_->setAttribute(Qt::WA_TransparentForMouseEvents);
    headerRow.layout->setContentsMargins(12, 0, 12, 0);
    headerRow.layout->addWidget(chevron_, 0, Qt::AlignVCenter);
    categoryHeader_ = header;
    nav->addWidget(header);

    categoryBox_ = new QWidget;
    categoryBox_->setObjectName("navContent");
    categoryLayout_ = new QVBoxLayout(categoryBox_);
    categoryLayout_->setContentsMargins(kCategoryIndent, 0, 0, 0);  // nested under "Categories"
    categoryLayout_->setSpacing(2);
    // Only shown when some entries have no category (e.g. after deleting a category).
    uncategorized_ = new NavItem("inbox", Text::tr("Uncategorized"), 0, categoryBox_);
    uncategorized_->hide();
    filters_->addButton(uncategorized_);
    categoryLayout_->addWidget(uncategorized_);

    // The category list and "Create new category" form one section that folds away when
    // the heading is clicked.
    categorySection_ = new FoldBox(content);
    auto* sectionLayout = new QVBoxLayout(categorySection_->content());
    sectionLayout->setContentsMargins(0, 0, 0, 0);
    sectionLayout->setSpacing(2);

    categoryScroll_ = new QScrollArea(categorySection_->content());
    categoryScroll_->setObjectName("navScroll");
    categoryScroll_->setWidget(categoryBox_);
    categoryScroll_->setWidgetResizable(true);
    categoryScroll_->setFrameShape(QFrame::NoFrame);
    categoryScroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    categoryScroll_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);  // gutter_ shows it instead

    // Drag and drop to reorder: the list accepts dropped categories and shows a line where
    // the dragged one will land; near its top or bottom edge it scrolls along.
    setAcceptDrops(true);  // the whole sidebar: see dragMoveEvent()
    dropLine_ = new QWidget(categoryBox_);
    dropLine_->setObjectName("dropLine");
    dropLine_->setAttribute(Qt::WA_StyledBackground);
    dropLine_->setAttribute(Qt::WA_TransparentForMouseEvents);
    dropLine_->hide();
    dragScrollTimer_ = new QTimer(this);
    dragScrollTimer_->setInterval(30);
    connect(dragScrollTimer_, &QTimer::timeout, this, [this] { autoScrollDuringDrag(); });
    // Grows with its rows (up to updateCategoryHeight()'s maximum), then scrolls.
    categoryScroll_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    sectionLayout->addWidget(categoryScroll_, 1);

    // Below the list, never scrolled away: create a new category.
    auto* newCategory = new QPushButton(categorySection_->content());
    newCategory->setObjectName("navAction");
    newCategory->setFixedHeight(kRowHeight);
    newCategory->setCursor(Qt::PointingHandCursor);
    newCategory->setFocusPolicy(Qt::TabFocus);
    const RowParts newRow = buildRow(newCategory, Text::tr("Create new category"), 12);
    newRow.icon->setPixmap(iconPixmap("plus", QColor(palette::kColorSky), kIconSize));
    newRow.text->setObjectName("navActionText");
    newCategory_ = newCategory;
    auto* newCategoryIndent = new QHBoxLayout;  // nested like the category rows above it
    newCategoryIndent->setContentsMargins(kCategoryIndent, 0, 0, 0);
    newCategoryIndent->addWidget(newCategory);
    sectionLayout->addLayout(newCategoryIndent);
    categorySection_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    nav->addWidget(categorySection_, 1);

    // Folding: each step sets the section's height; the chevron turns alongside.
    sectionAnimation_ = new QVariantAnimation(this);
    sectionAnimation_->setDuration(motion::kNormal);
    sectionAnimation_->setEasingCurve(motion::easing());
    connect(sectionAnimation_, &QVariantAnimation::valueChanged, this,
            [this](const QVariant& height) { categorySection_->setFixedHeight(height.toInt()); });
    connect(sectionAnimation_, &QVariantAnimation::finished, this, [this] {
        sectionAnimating_ = false;
        categorySection_->freeze(-1);
        categorySection_->setMinimumHeight(0);  // back to normal sizing by its layout
        categorySection_->setMaximumHeight(QWIDGETSIZE_MAX);
        categorySection_->setVisible(categoriesExpanded_);
        scheduleScrollingUpdate();
    });
    chevronAnimation_ = new QVariantAnimation(this);
    chevronAnimation_->setDuration(motion::kNormal);
    chevronAnimation_->setEasingCurve(motion::easing());
    connect(chevronAnimation_, &QVariantAnimation::valueChanged, this,
            [this](const QVariant& angle) { setChevronAngle(angle.toReal()); });

    auto* divider = new QFrame(content);
    divider->setObjectName("divider");
    divider->setFixedHeight(1);
    nav->addSpacing(10);
    nav->addWidget(divider);
    nav->addSpacing(10);

    // The Password Generator page: chosen like a filter (one row is chosen at a time).
    generator_ = new NavItem("zap", Text::tr("Password Generator"), 0, content);
    filters_->addButton(generator_);
    connect(generator_, &QPushButton::clicked, this, [this] { choose({SidebarSelection::Kind::Generator, 0}); });
    nav->addWidget(generator_);

    // The Security page (R4): weak, reused, old passwords. Chosen like the generator.
    security_ = new NavItem("shield", Text::tr("Security"), 0, content);
    filters_->addButton(security_);
    connect(security_, &QPushButton::clicked, this, [this] { choose({SidebarSelection::Kind::Security, 0}); });
    nav->addWidget(security_);

    // The Settings page: chosen like the generator.
    settings_ = new NavItem("settings", Text::tr("Settings"), 0, content);
    filters_->addButton(settings_);
    connect(settings_, &QPushButton::clicked, this, [this] { choose({SidebarSelection::Kind::Settings, 0}); });
    nav->addWidget(settings_);
    nav->addStretch(0);  // spare space goes here once the category list shows every row

    navScroll_ = new QScrollArea(this);
    navScroll_->setObjectName("navScroll");
    navScroll_->setWidget(content);
    navScroll_->setWidgetResizable(true);
    navScroll_->setFrameShape(QFrame::NoFrame);
    navScroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    navScroll_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);  // gutter_ shows it instead

    status_ = new StatusCard(this);

    auto* layout = new QVBoxLayout(this);
    // No right margin: the scroll area reaches the edge so its lane is the sidebar's right
    // margin. Everything outside the scroll area keeps the same 16 px margin itself.
    layout->setContentsMargins(16, layout::kSidebarTopPadding, 0, 16);
    layout->setSpacing(layout::kSidebarSpacing);
    auto* headerLayout = new QVBoxLayout(header_);
    headerLayout->setContentsMargins(0, 0, kGutter, 0);  // stays centred over the rows
    headerLayout->setSpacing(4);
    headerLayout->addStretch(1);  // spare height: a third above the logo, two thirds below
    headerLayout->addWidget(logo);
    headerLayout->addSpacing(4);
    headerLayout->addWidget(wordmark);
    headerLayout->addWidget(tagline);
    headerLayout->addStretch(2);
    // Exactly this tall, so the Vault button below lines up with the tops of the list and
    // detail cards (layout_metrics.h).
    header_->setFixedHeight(layout::kSidebarHeader);
    layout->addWidget(header_);
    layout->addWidget(navScroll_, 1);
    layout->addSpacing(12);
    auto* statusRow = new QHBoxLayout;
    statusRow->setContentsMargins(0, 0, kGutter, 0);
    statusRow->addWidget(status_);
    layout->addLayout(statusRow);

    gutter_ = new GutterScrollBar(this);
    // Re-check which area scrolls whenever their size, position or visibility changes.
    navScroll_->viewport()->installEventFilter(this);
    categoryScroll_->installEventFilter(this);

    // --- Wiring ---
    connect(allItems_, &QPushButton::clicked, this, [this] { choose({SidebarSelection::Kind::AllItems, 0}); });
    connect(favorites_, &QPushButton::clicked, this, [this] { choose({SidebarSelection::Kind::Favorites, 0}); });
    connect(uncategorized_, &QPushButton::clicked, this,
            [this] { choose({SidebarSelection::Kind::Uncategorized, 0}); });
    connect(header, &QPushButton::clicked, this, [this] { setCategoriesExpanded(!categoriesExpanded_); });
    connect(newCategory, &QPushButton::clicked, this, &Sidebar::addCategoryRequested);
    connect(status_, &StatusCard::lockRequested, this, &Sidebar::lockRequested);
    connect(status_, &StatusCard::quitRequested, this, &Sidebar::quitRequested);

    // Arrow keys: watch the rows' key presses.
    for (QWidget* row : {static_cast<QWidget*>(allItems_), static_cast<QWidget*>(favorites_),
                         categoryHeader_, static_cast<QWidget*>(uncategorized_), newCategory_}) {
        row->installEventFilter(this);
    }

    setCategoriesExpanded(true, false);
    allItems_->setChecked(true);
}

void Sidebar::setData(const std::vector<core::Category>& categories, const core::VaultCounts& counts) {
    const SidebarSelection wanted = selection_;
    // After a move, the rows slide from where they were: remember those places first.
    const bool slide = animateNextRebuild_ && motion::enabled() && isVisible();
    animateNextRebuild_ = false;
    const qlonglong movedId = refocusId_;
    std::vector<std::pair<qlonglong, QPoint>> before;
    if (slide) {
        for (const auto& [item, id] : categoryItems_) {
            before.emplace_back(id, item->pos());
        }
    }
    removeCategoryItems();

    for (const core::Category& category : categories) {
        auto* item = new NavItem(categoryIcon(category.icon), QString::fromStdString(category.name),
                                 0, categoryBox_);
        item->setCount(counts.in_category(category.id));
        item->setContextMenuPolicy(Qt::CustomContextMenu);  // right-click or the Menu key
        QToolButton* menuButton = item->addMenuButton(Text::tr("Edit or delete"));
        item->installEventFilter(this);
        const qlonglong id = category.id;
        connect(item, &QPushButton::clicked, this, [this, id] { choose({SidebarSelection::Kind::Category, id}); });
        connect(item, &QWidget::customContextMenuRequested, this,
                [this, item, id](const QPoint& pos) { showCategoryMenu(item, id, pos); });
        connect(menuButton, &QToolButton::clicked, this, [this, item, id, menuButton] {
            // Open the menu just under the "⋯" button.
            showCategoryMenu(item, id, menuButton->geometry().bottomLeft());
        });
        filters_->addButton(item);
        // Insert before the last row, Uncategorized.
        categoryLayout_->insertWidget(categoryLayout_->count() - 1, item);
        // Show it now: a row added to a sidebar that's already on screen starts hidden and
        // Qt would only show it later, after updateCategoryHeight() has measured the list.
        item->show();
        categoryItems_.emplace_back(item, id);
    }

    allItems_->setCount(counts.all);
    favorites_->setCount(counts.favorites);
    uncategorized_->setCount(counts.uncategorized);
    uncategorized_->setVisible(counts.uncategorized > 0);
    updateCategoryHeight();

    checkRowFor(wanted);  // keeps the selection if that row still exists
    // Scroll the selected category into view (e.g. one far down the list).
    for (const auto& [item, id] : categoryItems_) {
        if (item->isChecked()) {
            categoryScroll_->ensureWidgetVisible(item, 0, 0);
        }
    }
    // A category was just moved: its new row takes over the old row's focus.
    for (const auto& [item, id] : categoryItems_) {
        if (refocusId_ != 0 && id == refocusId_) {
            item->setFocus(refocusReason_);
            categoryScroll_->ensureWidgetVisible(item, 0, 0);
        }
    }
    refocusId_ = 0;

    if (slide) {
        categoryLayout_->activate();  // put the new rows in their final places now
        QPropertyAnimation* movedAnimation = nullptr;
        QWidget* movedItem = nullptr;
        std::vector<QPointer<QWidget>> passedOver;  // rows the moved one slides across
        for (const auto& [item, id] : categoryItems_) {
            const auto old = std::find_if(before.begin(), before.end(),
                                          [id = id](const auto& entry) { return entry.first == id; });
            if (old == before.end() || old->second == item->pos()) {
                continue;
            }
            auto* animation = new QPropertyAnimation(item, "pos", item);
            animation->setDuration(motion::kNormal);
            animation->setEasingCurve(motion::easing());
            animation->setStartValue(old->second);
            animation->setEndValue(item->pos());
            item->move(old->second);
            animation->start(QAbstractAnimation::DeleteWhenStopped);
            if (id != movedId) {
                passedOver.emplace_back(item);
            }
            if (id == movedId) {
                movedAnimation = animation;
                movedItem = item;
                // The moved category slides over the others, on a solid background so the
                // rows it passes don't show through.
                item->raise();
                item->setProperty("sliding", true);
                item->style()->unpolish(item);
                item->style()->polish(item);
                connect(animation, &QPropertyAnimation::finished, item, [item] {
                    item->setProperty("sliding", false);
                    item->style()->unpolish(item);
                    item->style()->polish(item);
                });
            }
        }
        // A row the moved one is crossing fades out quickly as it gets covered: once more than
        // 40% of it is under the moved row it is invisible, so no thin slivers of it (icon
        // tops, badge corners) poke out above or below the moved row.
        if (movedAnimation != nullptr && !passedOver.empty()) {
            for (const QPointer<QWidget>& row : passedOver) {
                row->setGraphicsEffect(new QGraphicsOpacityEffect(row));
            }
            auto fade = [movedItem, passedOver] {
                for (const QPointer<QWidget>& row : passedOver) {
                    if (row.isNull()) {
                        continue;
                    }
                    const int covered = row->geometry().intersected(movedItem->geometry()).height();
                    const qreal opacity = std::max(0.0, 1.0 - 2.5 * covered / std::max(1, row->height()));
                    static_cast<QGraphicsOpacityEffect*>(row->graphicsEffect())->setOpacity(opacity);
                }
            };
            fade();
            connect(movedAnimation, &QPropertyAnimation::valueChanged, movedItem, fade);
            connect(movedAnimation, &QPropertyAnimation::finished, movedItem, [passedOver] {
                for (const QPointer<QWidget>& row : passedOver) {
                    if (!row.isNull()) {
                        row->setGraphicsEffect(nullptr);
                    }
                }
            });
        }
    }
}

void Sidebar::updateCategoryHeight() {
    scrollUpdatePending_ = false;
    if (sectionAnimating_) {
        return;  // the section is folding or unfolding; decided again when it has finished
    }
    // The list may grow to exactly its rows' height (no empty space inside it), and may
    // shrink to two rows when the window is short; between those it scrolls.
    categoryLayout_->activate();
    const int rows = categoryLayout_->sizeHint().height();
    const int fewest = std::min(rows, 2 * kRowHeight + 2);
    categoryScroll_->setMaximumHeight(rows);
    categoryScroll_->setMinimumHeight(fewest);

    // Short window: make room so the menu fits with the list at its fewest rows, keeping the
    // pages pinned above the card. First the status card slims down, then the logo hides.
    // Worked out from the full-size layout every time, so the choice never flip-flops.
    navLayout_->invalidate();
    const int needed = navLayout_->minimumSize().height();
    const int cardSaving = status_->compactSaving();
    const int headerSaving = header_->sizeHint().height() + layout()->spacing();
    const int savedNow = (status_->isCompact() ? cardSaving : 0) + (header_->isHidden() ? headerSaving : 0);
    const int roomAtFullSize = navScroll_->height() - savedNow;
    const bool slimCard = roomAtFullSize < needed;
    const bool hideHeader = roomAtFullSize + cardSaving < needed;
    status_->setCompact(slimCard);
    header_->setVisible(!hideHeader);

    // Still too short (smaller than VAULT's minimum window): the whole column scrolls instead
    // and the list shows all its rows, so there is only ever one scrollbar.
    const int room = roomAtFullSize + (slimCard ? cardSaving : 0) + (hideHeader ? headerSaving : 0);
    const bool squeezed = needed > room;
    if (squeezed) {
        categoryScroll_->setMinimumHeight(rows);
    }
    gutter_->follow(squeezed ? navScroll_ : categoryScroll_);

    // The fold-away section may grow only as tall as what it holds (the list at its maximum
    // plus "Create new category"). Otherwise a tall window's spare height ends up inside it,
    // as gaps around the list, instead of below Settings.
    categorySection_->content()->layout()->invalidate();
    categorySection_->setMaximumHeight(categorySection_->content()->layout()->maximumSize().height());
}

void Sidebar::scheduleScrollingUpdate() {
    if (!scrollUpdatePending_) {
        scrollUpdatePending_ = true;
        QTimer::singleShot(0, this, [this] { updateCategoryHeight(); });  // after layouts settle
    }
}

void Sidebar::selectAllItems() {
    if (selection_.kind != SidebarSelection::Kind::AllItems) {
        choose({SidebarSelection::Kind::AllItems, 0});
    }
}

void Sidebar::select(const SidebarSelection& selection) {
    choose(selection);
}

void Sidebar::setUnlockedAt(const QTime& time) {
    status_->setUnlockedAt(time);
}

void Sidebar::setAutoLock(bool enabled, int secondsLeft, double fractionLeft, bool warning) {
    status_->setAutoLock(enabled, secondsLeft, fractionLeft, warning);
}

void Sidebar::clear() {
    removeCategoryItems();
    // Counts are vault data too: replace them with nothing.
    allItems_->clearCount();
    favorites_->clearCount();
    uncategorized_->clearCount();
    uncategorized_->hide();
    updateCategoryHeight();
    checkRowFor({});
}

bool Sidebar::eventFilter(QObject* watched, QEvent* event) {
    // (navScroll_ is created after some watched widgets, which already get events before then.)
    if ((navScroll_ != nullptr && watched == navScroll_->viewport()) || watched == categoryScroll_) {
        switch (event->type()) {
        case QEvent::Resize:
        case QEvent::Move:
        case QEvent::Show:
        case QEvent::Hide:
            scheduleScrollingUpdate();
            break;
        default:
            break;
        }
        return QWidget::eventFilter(watched, event);
    }
    for (const auto& [item, id] : categoryItems_) {
        if (watched != item) {
            continue;
        }
        if (event->type() == QEvent::MouseButtonPress) {
            auto* mouse = static_cast<QMouseEvent*>(event);
            if (mouse->button() == Qt::LeftButton) {
                pressPos_ = mouse->position().toPoint();
                pressedId_ = id;
            }
        } else if (event->type() == QEvent::MouseMove && pressedId_ == id) {
            auto* mouse = static_cast<QMouseEvent*>(event);
            // A drag starts once the mouse has moved a little; a plain click stays a click.
            if ((mouse->buttons() & Qt::LeftButton)
                && (mouse->position().toPoint() - pressPos_).manhattanLength() >= QApplication::startDragDistance()) {
                pressedId_ = 0;
                static_cast<QPushButton*>(item)->setDown(false);  // no click when the drag ends
                startCategoryDrag(item, id);
                return true;
            }
        } else if (event->type() == QEvent::MouseButtonRelease) {
            pressedId_ = 0;
        }
        break;
    }
    if (event->type() == QEvent::KeyPress) {
        const int key = static_cast<QKeyEvent*>(event)->key();
        // A category menu is open: F2 / Delete choose its items (a QMenu ignores them otherwise).
        if (auto* menu = qobject_cast<QMenu*>(watched); menu != nullptr) {
            if (key == Qt::Key_F2 || key == Qt::Key_Delete) {
                menuKeyChoice_ = key;
                menu->close();  // exec() returns; showCategoryMenu() reads menuKeyChoice_
                return true;
            }
            return QWidget::eventFilter(watched, event);
        }
        auto* row = qobject_cast<QPushButton*>(watched);
        const bool alt = static_cast<QKeyEvent*>(event)->modifiers() & Qt::AltModifier;
        if (alt && (key == Qt::Key_Up || key == Qt::Key_Down)) {
            for (const auto& [item, id] : categoryItems_) {
                if (watched == item) {
                    const int position = categoryPosition(id) + (key == Qt::Key_Down ? 1 : -1);
                    if (position >= 0 && position < static_cast<int>(categoryItems_.size())) {
                        requestMove(id, position, Qt::TabFocusReason);
                    }
                    return true;
                }
            }
        }
        if (row != nullptr && (key == Qt::Key_Up || key == Qt::Key_Down)) {
            moveFocus(row, key == Qt::Key_Down ? 1 : -1);
            return true;
        }
        for (const auto& [item, id] : categoryItems_) {
            if (watched == item && key == Qt::Key_F2) {
                emit renameCategoryRequested(id);
                return true;
            }
            if (watched == item && key == Qt::Key_Delete) {
                emit deleteCategoryRequested(id);
                return true;
            }
        }
        if (row != nullptr && (key == Qt::Key_Return || key == Qt::Key_Enter)) {
            row->click();  // Space already clicks a button; make Enter do the same
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void Sidebar::choose(const SidebarSelection& selection) {
    checkRowFor(selection);
    emit selectionChanged(selection_);
}

void Sidebar::checkRowFor(const SidebarSelection& selection) {
    using Kind = SidebarSelection::Kind;
    QPushButton* row = allItems_;
    selection_ = {};
    if (selection.kind == Kind::Favorites) {
        row = favorites_;
        selection_ = selection;
    } else if (selection.kind == Kind::Generator) {
        row = generator_;
        selection_ = selection;
    } else if (selection.kind == Kind::Settings) {
        row = settings_;
        selection_ = selection;
    } else if (selection.kind == Kind::Security) {
        row = security_;
        selection_ = selection;
    } else if (selection.kind == Kind::Uncategorized && !uncategorized_->isHidden()) {
        row = uncategorized_;
        selection_ = selection;
    } else if (selection.kind == Kind::Category) {
        for (const auto& [item, id] : categoryItems_) {
            if (id == selection.categoryId) {
                row = item;
                selection_ = selection;
            }
        }
    }
    row->setChecked(true);  // setChecked() doesn't emit clicked(), so no extra signal
    const bool inVault = selection_.kind != Kind::Generator && selection_.kind != Kind::Settings
                         && selection_.kind != Kind::Security;
    if (vaultPage_->property("current").toBool() != inVault) {
        vaultPage_->setProperty("current", inVault);
        vaultPage_->style()->unpolish(vaultPage_);
        vaultPage_->style()->polish(vaultPage_);
        // Off the blue pill the row is plain text: dark in the light theme, white in the dark one.
        if (auto* text = vaultPage_->findChild<QLabel*>("navPageText")) {
            text->setProperty("current", inVault);
            text->style()->unpolish(text);
            text->style()->polish(text);
        }
        if (auto* icon = vaultPage_->findChild<QLabel*>("navPageIcon")) {
            icon->setPixmap(iconPixmap("house", QColor(inVault ? palette::kTextOnAccent : palette::kTextPrimary), kIconSize));
        }
    }
}

void Sidebar::setCategoriesExpanded(bool expanded, bool animate) {
    categoriesExpanded_ = expanded;
    const bool smooth = animate && motion::enabled() && isVisible();
    const qreal angle = expanded ? 0.0 : -90.0;

    chevronAnimation_->stop();
    sectionAnimation_->stop();
    if (!smooth) {
        sectionAnimating_ = false;
        categorySection_->freeze(-1);
        setChevronAngle(angle);
        categorySection_->setMinimumHeight(0);
        categorySection_->setMaximumHeight(QWIDGETSIZE_MAX);
        categorySection_->setVisible(expanded);
        scheduleScrollingUpdate();
        return;
    }

    // Unfolding: find the height the section will end up with, then grow to it from 0.
    // Folding: shrink from its current height to 0 (it hides when the animation finishes).
    const int from = categorySection_->isVisible() ? categorySection_->height() : 0;
    int to = 0;
    int contentHeight = from;  // the content keeps this height while the box animates
    if (expanded) {
        sectionAnimating_ = false;
        categorySection_->freeze(-1);
        categorySection_->setMinimumHeight(0);
        categorySection_->setMaximumHeight(QWIDGETSIZE_MAX);
        categorySection_->show();
        updateCategoryHeight();  // the list's own height limits, as they will be
        navLayout_->activate();
        to = categorySection_->height();
        contentHeight = to;
    }
    sectionAnimating_ = true;
    categorySection_->freeze(contentHeight);
    gutter_->hide();  // comes back once the section has settled
    categorySection_->setFixedHeight(from);
    sectionAnimation_->setStartValue(from);
    sectionAnimation_->setEndValue(to);
    sectionAnimation_->start();

    chevronAnimation_->setStartValue(chevronAngle_);
    chevronAnimation_->setEndValue(angle);
    chevronAnimation_->start();
}

void Sidebar::setChevronAngle(qreal degrees) {
    chevronAngle_ = degrees;
    // Draw the down-pointing chevron turned by `degrees` around its centre.
    const QPixmap base = iconPixmap("chevron-down", QColor(palette::kTextMuted), 16);
    QPixmap turned(base.size());
    turned.setDevicePixelRatio(base.devicePixelRatio());
    turned.fill(Qt::transparent);
    QPainter painter(&turned);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    const QSizeF size = base.deviceIndependentSize();
    painter.translate(size.width() / 2, size.height() / 2);
    painter.rotate(degrees);
    painter.translate(-size.width() / 2, -size.height() / 2);
    painter.drawPixmap(0, 0, base);
    painter.end();
    chevron_->setPixmap(turned);
}

void Sidebar::removeCategoryItems() {
    for (const auto& [item, id] : categoryItems_) {
        filters_->removeButton(item);
        item->hide();
        item->deleteLater();  // deleted safely once Qt is back in its event loop
    }
    categoryItems_.clear();
}

void Sidebar::showCategoryMenu(NavItem* item, qlonglong categoryId, const QPoint& pos) {
    QMenu menu(this);
    menu.installEventFilter(this);  // so F2 / Delete work while the menu is open
    menuKeyChoice_ = 0;
    QAction* rename = menu.addAction(icon("pencil", QColor(palette::kTextSecondary), 16), Text::tr("Edit name or icon…"));
    rename->setShortcut(QKeySequence(Qt::Key_F2));  // shown in the menu as a hint
    menu.addSeparator();
    const int position = categoryPosition(categoryId);
    const int last = static_cast<int>(categoryItems_.size()) - 1;
    QAction* up = menu.addAction(icon("arrow-up", QColor(palette::kTextSecondary), 16), Text::tr("Move up"));
    up->setShortcut(QKeySequence(Qt::ALT | Qt::Key_Up));
    up->setEnabled(position > 0);
    QAction* down = menu.addAction(icon("arrow-down", QColor(palette::kTextSecondary), 16), Text::tr("Move down"));
    down->setShortcut(QKeySequence(Qt::ALT | Qt::Key_Down));
    down->setEnabled(position >= 0 && position < last);
    menu.addSeparator();
    QAction* remove = menu.addAction(icon("trash", QColor(palette::kDanger), 16), Text::tr("Delete…"));
    remove->setShortcut(QKeySequence(QKeySequence::Delete));
    item->setMenuOpen(true);
    const QAction* picked = menu.exec(item->mapToGlobal(pos));  // waits until the menu closes
    item->setMenuOpen(false);
    if (picked == up) {
        requestMove(categoryId, position - 1, Qt::OtherFocusReason);
    } else if (picked == down) {
        requestMove(categoryId, position + 1, Qt::OtherFocusReason);
    } else if (picked == rename || menuKeyChoice_ == Qt::Key_F2) {
        emit renameCategoryRequested(categoryId);
    } else if (picked == remove || menuKeyChoice_ == Qt::Key_Delete) {
        emit deleteCategoryRequested(categoryId);
    }
}

void Sidebar::moveFocus(QWidget* from, int step) {
    // The rows in screen order that can take focus right now.
    std::vector<QWidget*> rows = {allItems_, favorites_, categoryHeader_};
    if (categoriesExpanded_) {
        for (const auto& [item, id] : categoryItems_) {
            rows.push_back(item);
        }
        if (!uncategorized_->isHidden()) {
            rows.push_back(uncategorized_);
        }
        rows.push_back(newCategory_);
    }
    const auto it = std::find(rows.begin(), rows.end(), from);
    if (it == rows.end()) {
        return;
    }
    const auto index = static_cast<int>(it - rows.begin()) + step;
    if (index >= 0 && index < static_cast<int>(rows.size())) {
        QWidget* next = rows[static_cast<std::size_t>(index)];
        next->setFocus(Qt::TabFocusReason);  // shows the focus frame
        if (categoryBox_->isAncestorOf(next)) {
            categoryScroll_->ensureWidgetVisible(next, 0, 0);  // arrow keys scroll the list along
        }
        navScroll_->ensureWidgetVisible(next, 0, 0);  // and the column, if that is what scrolls
    }
}

int Sidebar::categoryPosition(qlonglong categoryId) const {
    for (std::size_t i = 0; i < categoryItems_.size(); ++i) {
        if (categoryItems_[i].second == categoryId) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void Sidebar::requestMove(qlonglong categoryId, int position, Qt::FocusReason focus) {
    refocusId_ = categoryId;  // setData() gives the moved row the focus
    refocusReason_ = focus;
    animateNextRebuild_ = true;  // and slides the rows into their new places
    emit moveCategoryRequested(categoryId, position);
}

void Sidebar::startCategoryDrag(QWidget* item, qlonglong categoryId) {
    // What follows the mouse: a slightly see-through picture of the row, on a solid rounded
    // backing (grab() would put Qt's default, light window colour behind the glass).
    const qreal ratio = item->devicePixelRatioF();
    QPixmap row(item->size() * ratio);
    row.setDevicePixelRatio(ratio);
    row.fill(Qt::transparent);
    {
        QPainter backing(&row);
        backing.setRenderHint(QPainter::Antialiasing);
        backing.setPen(Qt::NoPen);
        backing.setBrush(QColor(palette::kBgElevated));
        backing.drawRoundedRect(QRectF(QPointF(0, 0), QSizeF(item->size())), 10, 10);
    }
    item->render(&row, QPoint(), QRegion(), QWidget::DrawChildren);
    QPixmap ghost(row.size());
    ghost.setDevicePixelRatio(row.devicePixelRatio());
    ghost.fill(Qt::transparent);
    {
        QPainter painter(&ghost);
        painter.setOpacity(0.85);
        painter.drawPixmap(0, 0, row);
    }
    auto* data = new QMimeData;
    data->setData(kCategoryMime, QByteArray::number(categoryId));
    auto* drag = new QDrag(this);  // Qt deletes it when the drag is over
    drag->setMimeData(data);
    drag->setPixmap(ghost);
    drag->setHotSpot(pressPos_);

    // The row itself fades while it is being dragged.
    auto* fade = new QGraphicsOpacityEffect(item);
    fade->setOpacity(0.35);
    item->setGraphicsEffect(fade);

    pendingDrop_ = -1;
    drag->exec(Qt::MoveAction);  // waits until the drop (or Esc)
    item->setGraphicsEffect(nullptr);
    showDropLine(-1);
    dragScrollTimer_->stop();

    // Move only now that the drag is finished: the move rebuilds the rows, including the one
    // the drag started from. The drop position counts the row itself; once it is taken out,
    // every position below it is one less.
    const int from = categoryPosition(categoryId);
    if (pendingDrop_ >= 0 && from >= 0) {
        const int to = pendingDrop_ > from ? pendingDrop_ - 1 : pendingDrop_;
        if (to != from) {
            requestMove(categoryId, to, Qt::MouseFocusReason);
        }
    }
    pendingDrop_ = -1;
}

int Sidebar::dropPositionAt(const QPoint& posInBox) const {
    // Before the first row whose middle is below the mouse; after the last row otherwise.
    for (std::size_t i = 0; i < categoryItems_.size(); ++i) {
        const QRect rect = categoryItems_[i].first->geometry();
        if (posInBox.y() < rect.center().y()) {
            return static_cast<int>(i);
        }
    }
    return static_cast<int>(categoryItems_.size());
}

void Sidebar::showDropLine(int position) {
    if (position < 0 || categoryItems_.empty()) {
        dropLine_->hide();
        return;
    }
    const int count = static_cast<int>(categoryItems_.size());
    const QRect first = categoryItems_.front().first->geometry();
    int y = 0;
    if (position < count) {
        y = categoryItems_[static_cast<std::size_t>(position)].first->geometry().top() - 2;
    } else {
        y = categoryItems_.back().first->geometry().bottom() - 1;
    }
    dropLine_->setGeometry(first.left() + 8, std::max(0, y), first.width() - 16, 3);
    dropLine_->show();
    dropLine_->raise();
}

void Sidebar::dragEnterEvent(QDragEnterEvent* event) {
    if (!event->mimeData()->hasFormat(kCategoryMime) || !categorySection_->isVisible()) {
        event->ignore();  // not one of our categories (or the list is folded away)
        return;
    }
    event->acceptProposedAction();
    trackDrag(event->position().toPoint());
}

void Sidebar::dragMoveEvent(QDragMoveEvent* event) {
    if (!event->mimeData()->hasFormat(kCategoryMime) || !categorySection_->isVisible()) {
        event->ignore();
        return;
    }
    event->acceptProposedAction();
    trackDrag(event->position().toPoint());
}

void Sidebar::dragLeaveEvent(QDragLeaveEvent* /*event*/) {
    showDropLine(-1);
    dragScrollTimer_->stop();
    dragScrollStep_ = 0;
}

void Sidebar::dropEvent(QDropEvent* event) {
    showDropLine(-1);
    dragScrollTimer_->stop();
    dragScrollStep_ = 0;
    if (!event->mimeData()->hasFormat(kCategoryMime)) {
        event->ignore();
        return;
    }
    pendingDrop_ = dropPositionForSidebarPoint(event->position().toPoint());
    event->acceptProposedAction();  // the move itself happens once the drag has ended
}

int Sidebar::dropPositionForSidebarPoint(const QPoint& posInSidebar) const {
    // Above or below the visible part of the list counts as its first or last visible spot.
    QWidget* viewport = categoryScroll_->viewport();
    QPoint inViewport = viewport->mapFrom(this, posInSidebar);
    inViewport.setY(std::clamp(inViewport.y(), 0, std::max(0, viewport->height() - 1)));
    return dropPositionAt(categoryBox_->mapFrom(viewport, inViewport));
}

void Sidebar::trackDrag(const QPoint& posInSidebar) {
    showDropLine(dropPositionForSidebarPoint(posInSidebar));

    // Within kDragScrollZone of the list's top or bottom edge, or anywhere past it, the list
    // scrolls that way; the further out the mouse is, the faster.
    const int y = categoryScroll_->viewport()->mapFrom(this, posInSidebar).y();
    const int height = categoryScroll_->viewport()->height();
    int depth = 0;  // how far into the zone (or beyond it), in px; negative = upwards
    if (y < kDragScrollZone) {
        depth = y - kDragScrollZone;
    } else if (y > height - kDragScrollZone) {
        depth = y - (height - kDragScrollZone);
    }
    const int speed = std::min(4 + std::abs(depth) / 3, 30);  // px per tick
    dragScrollStep_ = depth == 0 ? 0 : (depth < 0 ? -speed : speed);
    if (dragScrollStep_ != 0 && !dragScrollTimer_->isActive()) {
        dragScrollTimer_->start();
    }
}

void Sidebar::autoScrollDuringDrag() {
    QScrollBar* bar = categoryScroll_->verticalScrollBar();
    if (dragScrollStep_ == 0 || bar->maximum() == 0) {
        dragScrollTimer_->stop();
        return;
    }
    bar->setValue(bar->value() + dragScrollStep_);
    // The mouse hasn't moved but the rows have: move the line along with them.
    showDropLine(dropPositionForSidebarPoint(mapFromGlobal(QCursor::pos())));
}

}  // namespace vault::ui
