#include "ui/widgets/sidebar.h"

#include <QButtonGroup>
#include <QColor>
#include <QEvent>
#include <QFocusEvent>
#include <QFile>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QScrollArea>
#include <QStyle>
#include <QTime>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include <utility>

#include "ui/icons.h"
#include "ui/palette.h"
#include "ui/theme.h"
#include "ui/widgets/row_layout.h"
#include "ui/widgets/status_card.h"

namespace vault::ui {

namespace {

constexpr int kWidth = 270;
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

// One sidebar row: icon, label, and an optional count badge on the right.
// Checkable: the checked row is the selected filter.
class NavItem : public QPushButton {
public:
    NavItem(const QString& iconName, const QString& text, int indent, QWidget* parent)
        : QPushButton(parent), iconName_(iconName) {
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
    }

    // While hovered or focused, a row with a menu shows "⋯" instead of its count.
    void updateHoverParts() {
        const bool showMenu = menuButton_ != nullptr && (hovered_ || focused_);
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
    bool hovered_ = false;
    bool focused_ = false;
};

Sidebar::Sidebar(QWidget* parent) : QWidget(parent) {
    setObjectName("sidebarPanel");
    setAttribute(Qt::WA_StyledBackground);  // paint the stylesheet background
    setFixedWidth(kWidth);

    // --- Logo ---
    auto* logo = new QLabel(this);
    logo->setPixmap(iconPixmap("shield", QColor(palette::kColorPrimary), 48));
    logo->setAlignment(Qt::AlignCenter);
    auto* wordmark = new QLabel("VAULT", this);
    wordmark->setFont(wordmarkFont(26));
    wordmark->setAlignment(Qt::AlignCenter);
    auto* tagline = new QLabel("Password Manager", this);
    tagline->setObjectName("subtitle");
    tagline->setAlignment(Qt::AlignCenter);

    // --- Navigation ---
    // Only the category rows scroll (categoryScroll_). Everything else keeps its place,
    // so "Create new category" and the pages below always stay just above the status card.
    // As a safety net, the whole column scrolls if the window is too short for even that.
    auto* content = new QWidget;
    content->setObjectName("navContent");
    auto* nav = new QVBoxLayout(content);
    nav->setContentsMargins(0, 0, 0, 0);
    nav->setSpacing(2);

    // "Vault": the page you are on. The only page until M11/M12, so always highlighted.
    auto* vaultPage = new QPushButton(content);
    vaultPage->setObjectName("navPage");
    vaultPage->setFixedHeight(44);
    vaultPage->setFocusPolicy(Qt::NoFocus);
    const RowParts vaultRow = buildRow(vaultPage, "Vault");
    vaultRow.icon->setPixmap(iconPixmap("house", QColor(palette::kTextPrimary), kIconSize));
    vaultRow.text->setObjectName("navPageText");
    nav->addWidget(vaultPage);
    nav->addSpacing(8);

    // Filters: exactly one is selected (QButtonGroup makes checkable buttons exclusive).
    filters_ = new QButtonGroup(this);
    filters_->setExclusive(true);

    allItems_ = new NavItem("list", "All Items", 0, content);
    favorites_ = new NavItem("star", "Favorites", 0, content);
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
    const RowParts headerRow = buildRow(header, "Categories");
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
    categoryLayout_->setContentsMargins(0, 0, 0, 0);
    categoryLayout_->setSpacing(2);
    // Only shown when some entries have no category (e.g. after deleting a category).
    uncategorized_ = new NavItem("inbox", "Uncategorized", kCategoryIndent, categoryBox_);
    uncategorized_->hide();
    filters_->addButton(uncategorized_);
    categoryLayout_->addWidget(uncategorized_);

    categoryScroll_ = new QScrollArea(content);
    categoryScroll_->setObjectName("navScroll");
    categoryScroll_->setWidget(categoryBox_);
    categoryScroll_->setWidgetResizable(true);
    categoryScroll_->setFrameShape(QFrame::NoFrame);
    categoryScroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    // Grows with its rows (up to updateCategoryHeight()'s maximum), then scrolls.
    categoryScroll_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    nav->addWidget(categoryScroll_, 1);

    // Below the list, never scrolled away: create a new category.
    auto* newCategory = new QPushButton(content);
    newCategory->setObjectName("navAction");
    newCategory->setFixedHeight(kRowHeight);
    newCategory->setCursor(Qt::PointingHandCursor);
    newCategory->setFocusPolicy(Qt::TabFocus);
    const RowParts newRow = buildRow(newCategory, "Create new category", 12 + kCategoryIndent);
    newRow.icon->setPixmap(iconPixmap("plus", QColor(palette::kColorSky), kIconSize));
    newRow.text->setObjectName("navActionText");
    newCategory_ = newCategory;
    nav->addWidget(newCategory);

    auto* divider = new QFrame(content);
    divider->setObjectName("divider");
    divider->setFixedHeight(1);
    nav->addSpacing(10);
    nav->addWidget(divider);
    nav->addSpacing(10);

    // Pages that arrive later: visible, but disabled until their milestone.
    struct LaterPage {
        const char* icon;
        const char* text;
        const char* tooltip;
    };
    for (const LaterPage& page : {LaterPage{"zap", "Password Generator", "Coming in M11"},
                                  LaterPage{"shield", "Security", "Coming later (after M10)"},
                                  LaterPage{"settings", "Settings", "Coming in M12"}}) {
        auto* item = new NavItem(page.icon, page.text, 0, content);
        item->setCheckable(false);
        item->setEnabled(false);
        item->setToolTip(page.tooltip);
        nav->addWidget(item);
    }
    nav->addStretch(0);  // spare space goes here once the category list shows every row

    auto* scroll = new QScrollArea(this);
    scroll->setObjectName("navScroll");
    scroll->setWidget(content);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    status_ = new StatusCard(this);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 22, 16, 16);
    layout->setSpacing(4);
    layout->addWidget(logo);
    layout->addSpacing(4);
    layout->addWidget(wordmark);
    layout->addWidget(tagline);
    layout->addSpacing(20);
    layout->addWidget(scroll, 1);
    layout->addSpacing(12);
    layout->addWidget(status_);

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

    setCategoriesExpanded(true);
    allItems_->setChecked(true);
}

void Sidebar::setData(const std::vector<core::Category>& categories, const core::VaultCounts& counts) {
    const SidebarSelection wanted = selection_;
    removeCategoryItems();

    for (const core::Category& category : categories) {
        auto* item = new NavItem(categoryIcon(category.icon), QString::fromStdString(category.name),
                                 kCategoryIndent, categoryBox_);
        item->setCount(counts.in_category(category.id));
        item->setContextMenuPolicy(Qt::CustomContextMenu);  // right-click or the Menu key
        QToolButton* menuButton = item->addMenuButton("Edit or delete");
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
}

void Sidebar::updateCategoryHeight() {
    // The list may grow to exactly its rows' height (no empty space inside it), and may
    // shrink to two rows when the window is short; between those it scrolls.
    categoryLayout_->activate();
    const int rows = categoryLayout_->sizeHint().height();
    categoryScroll_->setMaximumHeight(rows);
    categoryScroll_->setMinimumHeight(std::min(rows, 2 * kRowHeight + 2));
}

void Sidebar::selectAllItems() {
    if (selection_.kind != SidebarSelection::Kind::AllItems) {
        choose({SidebarSelection::Kind::AllItems, 0});
    }
}

void Sidebar::setUnlockedAt(const QTime& time) {
    status_->setUnlockedAt(time);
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
}

void Sidebar::setCategoriesExpanded(bool expanded) {
    categoriesExpanded_ = expanded;
    categoryScroll_->setVisible(expanded);
    newCategory_->setVisible(expanded);
    chevron_->setPixmap(iconPixmap(expanded ? "chevron-down" : "chevron-right",
                                   QColor(palette::kTextMuted), 16));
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
    QAction* rename = menu.addAction(icon("pencil", QColor(palette::kTextSecondary), 16), "Edit name or icon…");
    rename->setShortcut(QKeySequence(Qt::Key_F2));  // shown in the menu as a hint
    QAction* remove = menu.addAction(icon("trash", QColor(palette::kDanger), 16), "Delete…");
    remove->setShortcut(QKeySequence(QKeySequence::Delete));
    const QAction* picked = menu.exec(item->mapToGlobal(pos));  // waits until the menu closes
    if (picked == rename || menuKeyChoice_ == Qt::Key_F2) {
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
    }
}

}  // namespace vault::ui
