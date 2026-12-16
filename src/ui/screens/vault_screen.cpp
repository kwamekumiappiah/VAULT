#include "ui/screens/vault_screen.h"

#include <QActionGroup>
#include <QButtonGroup>
#include <QColor>
#include <QDateTime>
#include <QDesktopServices>
#include <QEvent>
#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QHBoxLayout>
#include <QItemSelectionModel>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QPushButton>
#include <QResizeEvent>
#include <QShortcut>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QStyle>
#include <QTime>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>
#include <string>
#include <utility>

#include "core/categories.h"
#include "core/url.h"
#include "core/vault_stats.h"
#include "ui/dialogs/category_dialog.h"
#include "ui/dialogs/confirm_dialog.h"
#include "ui/entry_list_model.h"
#include "ui/icons.h"
#include "ui/painting.h"
#include "ui/palette.h"
#include "ui/theme.h"
#include "ui/widgets/entry_detail.h"
#include "ui/widgets/entry_row_delegate.h"
#include "ui/widgets/overlay_scroll_bar.h"
#include "ui/widgets/sidebar.h"

namespace vault::ui {

namespace {

constexpr int kDashboardWidth = 320;
constexpr int kShowDashboardFrom = 1110;  // narrower than this: the dashboard column hides
                                          // (the sidebar is not part of this screen; see AppWindow)

QFrame* makeCard(QWidget* parent) {
    auto* card = new QFrame(parent);
    card->setObjectName("card");
    return card;
}

// An empty dashboard card with its title. The contents arrive in R4.
QFrame* makePlaceholderCard(const QString& title, QWidget* parent) {
    QFrame* card = makeCard(parent);
    auto* heading = new QLabel(title, card);
    heading->setObjectName("cardTitle");
    auto* note = new QLabel("Coming in R4", card);
    note->setObjectName("hint");

    auto* layout = new QVBoxLayout(card);
    layout->setContentsMargins(18, 16, 18, 16);
    layout->setSpacing(6);
    layout->addWidget(heading);
    layout->addWidget(note);
    layout->addStretch();
    return card;
}

}  // namespace

VaultScreen::VaultScreen(QWidget* parent) : QWidget(parent) {
    // --- Sidebar (logo, filters, status card) ---
    sidebar_ = new Sidebar(this);

    // --- Page header ("My Vault"); the banner image arrives in R4 ---
    auto* header = new QWidget(this);
    header->setObjectName("pageHeader");
    header->setFixedHeight(110);

    auto* pageTitle = new QLabel("My Vault", header);
    pageTitle->setObjectName("pageTitle");
    auto* pageSubtitle = new QLabel("Welcome back.", header);
    pageSubtitle->setObjectName("pageSubtitle");

    auto* headerLayout = new QVBoxLayout(header);
    headerLayout->setContentsMargins(28, 18, 28, 18);
    headerLayout->setSpacing(2);
    headerLayout->addStretch();
    headerLayout->addWidget(pageTitle);
    headerLayout->addWidget(pageSubtitle);
    headerLayout->addStretch();

    // --- List card: tabs + sort, search + filter, list, footer ---
    auto* listCard = new QFrame(this);
    listCard->setObjectName("listCard");  // darker than the other cards; the rows sit lighter on it
    listCard->setMinimumWidth(340);

    listTabBar_ = new QWidget(listCard);
    QWidget* tabBar = listTabBar_;
    tabBar->installEventFilter(this);  // the tabs refit when the card's width changes
    auto* tabRow = new QHBoxLayout(tabBar);
    tabRow->setContentsMargins(0, 0, 0, 0);
    tabRow->setSpacing(6);
    listTabs_ = new QButtonGroup(this);
    struct TabSpec { const char* text; const char* icon; bool counted; };
    const TabSpec tabSpecs[] = {{"All Items", "list", true}, {"Favorites", "star", true}, {"Recent", "clock", false}};
    for (int i = 0; i < 3; ++i) {
        // A pill: [icon] Name [count]. The labels let clicks through to the button.
        ListTabParts parts;
        parts.iconName = tabSpecs[i].icon;
        parts.button = new QPushButton(tabBar);
        parts.button->setObjectName("listTab");
        parts.button->setCheckable(true);
        parts.button->setCursor(Qt::PointingHandCursor);
        parts.button->setAccessibleName(tabSpecs[i].text);
        parts.icon = new QLabel(parts.button);
        parts.text = new QLabel(tabSpecs[i].text, parts.button);
        parts.text->setObjectName("tabText");
        parts.badge = new QLabel(parts.button);
        parts.badge->setObjectName("tabBadge");
        parts.badge->setAlignment(Qt::AlignCenter);
        parts.badge->setVisible(tabSpecs[i].counted);
        parts.badge->setFixedHeight(24);  // a small chip inside the 38 px pill
        auto* pill = new QHBoxLayout(parts.button);
        pill->setContentsMargins(12, 0, 10, 0);
        pill->setSpacing(8);
        for (QLabel* label : {parts.icon, parts.text, parts.badge}) {
            label->setAttribute(Qt::WA_TransparentForMouseEvents);
            pill->addWidget(label);
        }
        parts.button->setFixedHeight(38);
        // The chosen tab glows (a soft blue shadow all round); switched on in refreshListTabs().
        auto* glow = new QGraphicsDropShadowEffect(parts.button);
        glow->setColor(QColor(palette::kColorPrimary));
        glow->setBlurRadius(18);
        glow->setOffset(0, 0);
        glow->setEnabled(false);
        parts.button->setGraphicsEffect(glow);
        listTabs_->addButton(parts.button, i);
        tabRow->addWidget(parts.button);
        listTabParts_.push_back(parts);
    }
    listTabs_->button(0)->setChecked(true);
    tabRow->addStretch();

    sortButton_ = new QToolButton(listCard);
    sortButton_->setObjectName("listTool");
    sortButton_->setIcon(icon("arrow-up-down", QColor(palette::kTextPrimary), 18));
    sortButton_->setIconSize(QSize(18, 18));
    sortButton_->setFixedSize(44, 44);
    sortButton_->setPopupMode(QToolButton::InstantPopup);
    sortButton_->setCursor(Qt::PointingHandCursor);
    auto* sortMenu = new QMenu(sortButton_);
    auto* sortGroup = new QActionGroup(sortMenu);
    struct SortSpec { const char* text; core::SortOrder order; };
    const SortSpec sorts[] = {{"Name (A to Z)", core::SortOrder::NameAscending},
                              {"Name (Z to A)", core::SortOrder::NameDescending},
                              {"Recently updated", core::SortOrder::RecentlyUpdated},
                              {"Recently added", core::SortOrder::RecentlyAdded}};
    for (const SortSpec& spec : sorts) {
        QAction* action = sortMenu->addAction(spec.text);
        action->setCheckable(true);
        action->setChecked(spec.order == sort_);
        sortGroup->addAction(action);
        const core::SortOrder order = spec.order;
        const QString text = spec.text;
        connect(action, &QAction::triggered, this, [this, order, text] {
            sort_ = order;
            sortButton_->setToolTip("Sort: " + text);
            applyFilter();
        });
    }
    sortButton_->setMenu(sortMenu);
    sortButton_->setToolTip("Sort: Name (A to Z)");
    tabRow->addWidget(sortButton_);

    search_ = new QLineEdit(listCard);
    search_->setObjectName("listSearch");
    search_->setPlaceholderText("Search credentials...");
    search_->setClearButtonEnabled(true);
    search_->setFixedHeight(44);
    searchIcon_ = new QLabel(search_);  // a 20 px icon (a QLineEdit action would shrink it to 16)
    searchIcon_->setPixmap(iconPixmap("search", QColor(palette::kTextSecondary), 20));
    searchIcon_->setAttribute(Qt::WA_TransparentForMouseEvents);
    searchKeycap_ = new QLabel("Ctrl + F", search_);
    searchKeycap_->setObjectName("keycap");
    searchKeycap_->setAttribute(Qt::WA_TransparentForMouseEvents);
    search_->installEventFilter(this);  // keeps the icon and key-cap in place on resize
    connect(search_, &QLineEdit::textChanged, this, [this] { placeSearchExtras(); });

    filterButton_ = new QToolButton(listCard);
    filterButton_->setObjectName("listTool");
    filterButton_->setIcon(icon("funnel", QColor(palette::kTextPrimary), 18));
    filterButton_->setIconSize(QSize(18, 18));
    filterButton_->setFixedSize(44, 44);
    filterButton_->setPopupMode(QToolButton::InstantPopup);
    filterButton_->setCursor(Qt::PointingHandCursor);
    filterButton_->setToolTip("Filter by tags");
    filterMenu_ = new QMenu(filterButton_);
    filterButton_->setMenu(filterMenu_);
    connect(filterMenu_, &QMenu::aboutToShow, this, &VaultScreen::rebuildFilterMenu);

    auto* searchRow = new QHBoxLayout;
    searchRow->setSpacing(12);
    searchRow->addWidget(search_, 1);
    searchRow->addWidget(filterButton_);

    model_ = new EntryListModel(this);
    listStack_ = new QStackedWidget(listCard);
    listHolder_ = new QWidget(listStack_);
    list_ = new QListView(listHolder_);
    list_->setObjectName("entryList");
    list_->setModel(model_);
    list_->setSelectionMode(QAbstractItemView::SingleSelection);
    list_->setUniformItemSizes(true);
    list_->setMouseTracking(true);  // the star and "..." light up under the mouse
    list_->viewport()->installEventFilter(this);
    list_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);  // rows always fit the card's width
    list_->setResizeMode(QListView::Adjust);                      // re-lay rows out when the list resizes
    // The scrollbar floats in the card's right padding, beside the rows (never over them).
    new OverlayScrollBar(list_, listCard);
    auto* rowDelegate = new EntryRowDelegate(list_);
    list_->setItemDelegate(rowDelegate);
    auto* holderLayout = new QVBoxLayout(listHolder_);
    holderLayout->setContentsMargins(0, 0, 0, 0);
    holderLayout->addWidget(list_);
    holderLayout->addStretch();
    listHolder_->installEventFilter(this);  // fits the list to whole rows on resize
    emptyLabel_ = new QLabel(listStack_);
    emptyLabel_->setObjectName("hint");
    emptyLabel_->setAlignment(Qt::AlignCenter);
    emptyLabel_->setWordWrap(true);
    listStack_->addWidget(listHolder_);
    listStack_->addWidget(emptyLabel_);

    footer_ = new QLabel(listCard);
    footer_->setObjectName("listFooter");

    // The rows draw their card 4 px in from each side (room for the chosen row's glow), so
    // everything else is indented 4 px too: then the rows line up with the search and buttons.
    auto* topRows = new QVBoxLayout;
    topRows->setContentsMargins(4, 0, 4, 0);
    topRows->setSpacing(14);
    topRows->addWidget(tabBar);
    topRows->addLayout(searchRow);

    auto* listLayout = new QVBoxLayout(listCard);
    listLayout->setContentsMargins(12, 16, 12, 14);
    listLayout->setSpacing(12);
    listLayout->addLayout(topRows);
    listLayout->addWidget(listStack_, 1);
    listLayout->addSpacing(4);
    listLayout->addWidget(footer_);
    footer_->setContentsMargins(12, 0, 4, 0);

    connect(listTabs_, &QButtonGroup::idClicked, this, [this](int id) {
        tab_ = id == 1 ? core::ListTab::Favorites : id == 2 ? core::ListTab::Recent : core::ListTab::All;
        sortButton_->setEnabled(tab_ != core::ListTab::Recent);  // Recent is always newest first
        refreshListTabs();
        applyFilter();
    });
    refreshListTabs();
    connect(rowDelegate, &EntryRowDelegate::favoriteToggled, this, &VaultScreen::toggleFavorite);
    connect(rowDelegate, &EntryRowDelegate::menuRequested, this, &VaultScreen::showRowMenu);

    // --- Detail card ---
    QFrame* detailCard = makeCard(this);
    detailCard->setMinimumWidth(380);
    detail_ = new EntryDetail(detailCard);
    auto* detailLayout = new QVBoxLayout(detailCard);
    detailLayout->setContentsMargins(0, 0, 0, 0);
    detailLayout->addWidget(detail_);

    // --- Dashboard column (filled in R4) ---
    dashboard_ = new QWidget(this);
    dashboard_->setFixedWidth(kDashboardWidth);
    auto* dashboardLayout = new QVBoxLayout(dashboard_);
    dashboardLayout->setContentsMargins(0, 0, 0, 0);
    dashboardLayout->setSpacing(16);
    dashboardLayout->addWidget(makePlaceholderCard("Vault Health", dashboard_), 3);
    dashboardLayout->addWidget(makePlaceholderCard("Quick Actions", dashboard_), 2);
    dashboardLayout->addWidget(makePlaceholderCard("Insights", dashboard_), 2);

    // --- Assemble: sidebar | (header over list + detail) | dashboard ---
    auto* columns = new QHBoxLayout;
    columns->setSpacing(16);
    columns->addWidget(listCard, 5);
    columns->addWidget(detailCard, 6);

    auto* centre = new QVBoxLayout;
    centre->setSpacing(16);
    centre->addWidget(header);
    centre->addLayout(columns, 1);

    auto* mainArea = new QHBoxLayout;
    mainArea->setContentsMargins(20, 20, 20, 20);
    mainArea->setSpacing(16);
    mainArea->addLayout(centre, 1);
    mainArea->addWidget(dashboard_);

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addLayout(mainArea, 1);  // the sidebar is placed by AppWindow

    // --- Wiring ---
    connect(sidebar_, &Sidebar::selectionChanged, this, &VaultScreen::applySelection);
    connect(sidebar_, &Sidebar::addCategoryRequested, this, &VaultScreen::addCategory);
    connect(sidebar_, &Sidebar::renameCategoryRequested, this, &VaultScreen::renameCategory);
    connect(sidebar_, &Sidebar::deleteCategoryRequested, this, &VaultScreen::deleteCategory);
    connect(sidebar_, &Sidebar::moveCategoryRequested, this, &VaultScreen::moveCategory);
    connect(sidebar_, &Sidebar::lockRequested, this, &VaultScreen::lockRequested);
    connect(sidebar_, &Sidebar::quitRequested, this, &VaultScreen::quitRequested);
    connect(search_, &QLineEdit::textChanged, this, &VaultScreen::onSearchTextChanged);
    // The detail follows the chosen (selected) row, not the keyboard cursor: see handleListKey().
    connect(list_->selectionModel(), &QItemSelectionModel::selectionChanged, this, &VaultScreen::onEntrySelectionChanged);
    list_->installEventFilter(this);  // arrow keys move the cursor only

    connect(detail_, &EntryDetail::copyUsernameRequested, this, [this] { copyField(detail_->shownId(), "username"); });
    connect(detail_, &EntryDetail::copyPasswordRequested, this, [this] { copyField(detail_->shownId(), "password"); });
    connect(detail_, &EntryDetail::copyUrlRequested, this, [this] { copyField(detail_->shownId(), "url"); });
    connect(detail_, &EntryDetail::openUrlRequested, this, [this] { openWebsite(detail_->shownId()); });
    connect(detail_, &EntryDetail::revealPasswordRequested, this, [this] { revealPassword(detail_->shownId()); });
    connect(detail_, &EntryDetail::favoriteToggleRequested, this, [this] { toggleFavorite(detail_->shownId()); });

    auto* findShortcut = new QShortcut(QKeySequence::Find, this);
    connect(findShortcut, &QShortcut::activated, this, [this] {
        search_->setFocus();
        search_->selectAll();
    });
}

void VaultScreen::loadVault(core::VaultData* vault) {
    vault_ = vault;
    sidebar_->clear();  // start from All Items
    sidebar_->setUnlockedAt(QTime::currentTime());
    {
        const QSignalBlocker blockSearch(search_);
        search_->clear();
    }
    sidebarFilter_ = core::EntryFilter{};
    tagFilter_.clear();
    withoutCategory_ = false;
    refreshVault();
}

void VaultScreen::clearSensitiveData() {
    const QSignalBlocker blockSearch(search_);
    model_->clear();
    detail_->clear();
    search_->clear();
    sidebar_->clear();
    vault_ = nullptr;
    sidebarFilter_ = core::EntryFilter{};
    tagFilter_.clear();
    withoutCategory_ = false;
    emptyLabel_->clear();
    footer_->clear();
    for (const ListTabParts& parts : listTabParts_) {
        parts.badge->clear();
    }
    listStack_->setCurrentWidget(listHolder_);
}

void VaultScreen::hideRevealedPassword() {
    detail_->hidePassword();
}

void VaultScreen::setGlobalSearch(const QString& text) {
    sidebar_->selectAllItems();      // whole vault: switch to All Items
    search_->setText(text);          // filters through onSearchTextChanged
}

void VaultScreen::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    dashboard_->setVisible(event->size().width() >= kShowDashboardFrom);
}

void VaultScreen::applySelection(const SidebarSelection& selection) {
    using Kind = SidebarSelection::Kind;
    sidebarFilter_.favorites_only = selection.kind == Kind::Favorites;
    sidebarFilter_.uncategorized_only = selection.kind == Kind::Uncategorized;
    if (selection.kind == Kind::Category) {
        sidebarFilter_.category_id = static_cast<std::int64_t>(selection.categoryId);
    } else {
        sidebarFilter_.category_id.reset();
    }
    applyFilter();
}

void VaultScreen::addCategory() {
    if (vault_ == nullptr) {
        return;
    }
    CategoryDialog dialog(CategoryDialog::Mode::Create, QString(), "folder", 0,
                          [this](const std::string& name) {
                              return core::validate_category_name(name, vault_->categories);
                          },
                          window());
    if (dialog.exec() == QDialog::Accepted) {  // exec() waits until the dialog closes
        core::add_category(vault_->categories, dialog.name().toStdString(), dialog.iconName().toStdString());
        refreshVault();
    }
}

void VaultScreen::renameCategory(qlonglong categoryId) {
    const core::Category* category = vault_ != nullptr ? findCategory(categoryId) : nullptr;
    if (category == nullptr) {
        return;
    }
    CategoryDialog dialog(CategoryDialog::Mode::Edit, QString::fromStdString(category->name),
                          QString::fromStdString(category->icon),
                          core::count_entries(vault_->entries).in_category(categoryId),
                          [this, categoryId](const std::string& name) {
                              return core::validate_category_name(name, vault_->categories, categoryId);
                          },
                          window());
    if (dialog.exec() == QDialog::Accepted) {
        core::rename_category(vault_->categories, categoryId, dialog.name().toStdString(),
                              dialog.iconName().toStdString());
        refreshVault();
    }
}

void VaultScreen::deleteCategory(qlonglong categoryId) {
    const core::Category* category = vault_ != nullptr ? findCategory(categoryId) : nullptr;
    if (category == nullptr) {
        return;
    }
    const std::size_t items = core::count_entries(vault_->entries).in_category(categoryId);
    const QString name = QString::fromStdString(category->name);
    const QString message =
        items == 0 ? QString("Delete the category \u201c%1\u201d? It has no items.").arg(name)
                   : QString("Delete the category \u201c%1\u201d? Its %2 %3 stay in your vault under Uncategorized.")
                         .arg(name)
                         .arg(items)
                         .arg(QString(items == 1 ? "item" : "items"));
    ConfirmDialog dialog("Delete category", message, "Delete", window());
    if (dialog.exec() == QDialog::Accepted) {
        core::delete_category(vault_->categories, vault_->entries, categoryId);
        refreshVault();  // the sidebar falls back to All Items if this category was selected
    }
}

void VaultScreen::moveCategory(qlonglong categoryId, int position) {
    if (vault_ != nullptr && position >= 0
        && core::move_category(vault_->categories, categoryId, static_cast<std::size_t>(position))) {
        refreshVault();  // the sidebar rebuilds its rows in the new order, keeping the selection
    }
}

void VaultScreen::onSearchTextChanged(const QString& text) {
    sidebarFilter_.query = text.trimmed().toStdString();
    applyFilter(false);  // no fade while typing
}

void VaultScreen::onEntrySelectionChanged() {
    const QModelIndexList chosen = list_->selectionModel()->selectedIndexes();
    const core::Entry* entry = chosen.isEmpty() ? nullptr : model_->entryAt(chosen.first().row());
    if (entry == nullptr) {
        detail_->clear();
        return;
    }
    detail_->showEntry(*entry, categoryName(entry->category_id), categoryIcon(entry->category_id));
}

core::EntryFilter VaultScreen::currentFilter() const {
    core::EntryFilter filter = sidebarFilter_;
    filter.tags = tagFilter_;
    filter.uncategorized_only = filter.uncategorized_only || withoutCategory_;
    return filter;
}

void VaultScreen::applyFilter(bool fade) {
    if (fade) {
        crossFade(listStack_, QColor(palette::kBgDeep));  // the old rows fade into the new ones
    }
    const std::int64_t keep = detail_->shownId();
    model_->setView(currentFilter(), tab_, sort_);  // resets the model, dropping the selection
    if (keep != 0 && model_->rowOf(keep) >= 0) {
        selectEntry(keep);  // still listed: stays selected (and the detail stays as it is)
    } else {
        detail_->clear();
    }
    updateListChrome();
}

void VaultScreen::updateListChrome() {
    const std::size_t total = vault_ != nullptr ? vault_->entries.size() : 0;
    const core::TabCounts counts =
        vault_ != nullptr ? core::count_tabs(vault_->entries, currentFilter()) : core::TabCounts{};
    listTabParts_[0].badge->setText(QString::number(counts.all));
    listTabParts_[1].badge->setText(QString::number(counts.favorites));
    listTabParts_[2].badge->setText(QString::number(counts.recent));  // hidden: Recent shows no count
    for (const ListTabParts& parts : listTabParts_) {
        parts.badge->setMinimumWidth(parts.badge->fontMetrics().horizontalAdvance(parts.badge->text()) + 16);
    }
    fitListTabs();

    const bool filtering = !tagFilter_.empty() || withoutCategory_;
    filterButton_->setProperty("active", filtering);

    filterButton_->style()->unpolish(filterButton_);
    filterButton_->style()->polish(filterButton_);

    const int shown = model_->rowCount();
    footer_->setText(QString("Showing %1 of %2 %3").arg(shown).arg(total).arg(total == 1 ? "item" : "items"));

    if (shown == 0) {
        QString message = "No items in this category yet.";
        if (!sidebarFilter_.query.empty()) {
            message = "No items match your search.";
        } else if (filtering) {
            message = "No items match the filter.";
        } else if (tab_ == core::ListTab::Recent) {
            message = "Nothing used yet.\nItems you copy, reveal or open show up here.";
        } else if (tab_ == core::ListTab::Favorites || sidebarFilter_.favorites_only) {
            message = "No favorites yet.\nClick the star on an item to add it.";
        }
        emptyLabel_->setText(message);
        listStack_->setCurrentWidget(emptyLabel_);
    } else {
        listStack_->setCurrentWidget(listHolder_);
    }
}

void VaultScreen::rebuildFilterMenu() {
    filterMenu_->clear();
    if (vault_ == nullptr) {
        return;
    }
    QAction* heading = filterMenu_->addAction("Show items with any of these tags:");
    heading->setEnabled(false);
    const std::vector<std::string> tags = core::all_tags(vault_->entries);
    if (tags.empty()) {
        filterMenu_->addAction("(no tags yet)")->setEnabled(false);
    }
    for (const std::string& tag : tags) {
        QAction* action = filterMenu_->addAction(QString::fromStdString(tag));
        action->setCheckable(true);
        action->setChecked(std::find(tagFilter_.begin(), tagFilter_.end(), tag) != tagFilter_.end());
        connect(action, &QAction::toggled, this, [this, tag](bool on) {
            tagFilter_.erase(std::remove(tagFilter_.begin(), tagFilter_.end(), tag), tagFilter_.end());
            if (on) {
                tagFilter_.push_back(tag);
            }
            applyFilter();
        });
    }
    filterMenu_->addSeparator();
    QAction* without = filterMenu_->addAction("Only items without a category");
    without->setCheckable(true);
    without->setChecked(withoutCategory_);
    connect(without, &QAction::toggled, this, [this](bool on) {
        withoutCategory_ = on;
        applyFilter();
    });
    filterMenu_->addSeparator();
    QAction* clearAll = filterMenu_->addAction("Clear filters");
    clearAll->setEnabled(!tagFilter_.empty() || withoutCategory_);
    connect(clearAll, &QAction::triggered, this, [this] {
        tagFilter_.clear();
        withoutCategory_ = false;
        applyFilter();
    });
}

void VaultScreen::selectEntry(std::int64_t id) {
    const int row = model_->rowOf(id);
    if (row < 0) {
        return;
    }
    const QModelIndex index = model_->index(row);
    list_->selectionModel()->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect);
    list_->scrollTo(index);
}

void VaultScreen::reloadEntries() {
    if (vault_ == nullptr) {
        return;
    }
    const std::int64_t keep = detail_->shownId();
    model_->setEntries(vault_->entries);  // the list keeps its own copy
    if (keep != 0 && model_->rowOf(keep) >= 0) {
        selectEntry(keep);  // same entry: the detail refreshes in place
    } else {
        detail_->clear();
    }
    updateListChrome();
}

void VaultScreen::toggleFavorite(qlonglong entryId) {
    if (vault_ == nullptr || !core::toggle_favorite(vault_->entries, entryId)) {
        return;
    }
    sidebar_->setData(vault_->categories, core::count_entries(vault_->entries));  // Favorites count
    reloadEntries();
}

void VaultScreen::showRowMenu(qlonglong entryId, const QPoint& globalPos) {
    const core::Entry* entry = findEntry(entryId);
    if (entry == nullptr) {
        return;
    }
    QMenu menu(this);
    QAction* copyUser = menu.addAction(icon("user", QColor(palette::kTextSecondary), 16), "Copy username");
    QAction* copyPass = menu.addAction(icon("lock", QColor(palette::kTextSecondary), 16), "Copy password");
    QAction* open = menu.addAction(icon("external-link", QColor(palette::kTextSecondary), 16), "Open website");
    copyUser->setEnabled(!entry->username.empty());
    copyPass->setEnabled(!entry->password.empty());
    open->setEnabled(core::is_openable_web_url(entry->url));
    QAction* chosen = menu.exec(globalPos);  // waits until the menu closes
    if (chosen == copyUser) {
        copyField(entryId, "username");
    } else if (chosen == copyPass) {
        copyField(entryId, "password");
    } else if (chosen == open) {
        openWebsite(entryId);
    }
}

void VaultScreen::copyField(std::int64_t id, const char* field) {
    const core::Entry* entry = findEntry(id);
    if (entry == nullptr) {
        return;
    }
    const std::string which = field;
    if (which == "password") {
        emit copyRequested(QString::fromStdString(entry->password), true, "Password");
    } else if (which == "username") {
        emit copyRequested(QString::fromStdString(entry->username), false, "Username");
    } else {
        emit copyRequested(QString::fromStdString(entry->url), false, "Website");
    }
    markUsed(id);
}

void VaultScreen::revealPassword(std::int64_t id) {
    const core::Entry* entry = findEntry(id);
    if (entry == nullptr || id != detail_->shownId()) {
        return;
    }
    detail_->revealPassword(QString::fromStdString(entry->password));
    markUsed(id);
}

void VaultScreen::openWebsite(std::int64_t id) {
    const core::Entry* entry = findEntry(id);
    // Only plain web addresses are handed to the browser (never file:, mailto:, programs...).
    if (entry == nullptr || !core::is_openable_web_url(entry->url)) {
        return;
    }
    const QUrl url(QString::fromStdString(entry->url), QUrl::StrictMode);
    const QString scheme = url.scheme().toLower();
    if (!url.isValid() || (scheme != "http" && scheme != "https") || url.host().isEmpty()) {
        return;
    }
    QDesktopServices::openUrl(url);
    markUsed(id);
}

void VaultScreen::markUsed(std::int64_t id) {
    if (vault_ != nullptr && core::mark_used(vault_->entries, id, QDateTime::currentSecsSinceEpoch())) {
        reloadEntries();  // Recent tab order and count, "Last used" in the detail
    }
}

void VaultScreen::refreshVault() {
    if (vault_ == nullptr) {
        return;
    }
    sidebar_->setData(vault_->categories, core::count_entries(vault_->entries));
    model_->setCategories(vault_->categories);
    model_->setEntries(vault_->entries);  // the list keeps its own copy
    applySelection(sidebar_->selection());  // re-filters (and falls back to All Items if needed)
}

bool VaultScreen::handleListKey(QKeyEvent* event) {
    const int rows = model_->rowCount();
    if (rows == 0 || event->modifiers() & (Qt::ControlModifier | Qt::AltModifier)) {
        return false;
    }
    const QModelIndex current = list_->currentIndex();
    int row = current.isValid() ? current.row() : -1;
    const int page = std::max(1, list_->viewport()->height() / std::max(1, list_->sizeHintForRow(0)) - 1);
    switch (event->key()) {
    case Qt::Key_Down:     row = row < 0 ? 0 : row + 1; break;
    case Qt::Key_Up:       row = row < 0 ? 0 : row - 1; break;
    case Qt::Key_Home:     row = 0; break;
    case Qt::Key_End:      row = rows - 1; break;
    case Qt::Key_PageDown: row = row < 0 ? 0 : row + page; break;
    case Qt::Key_PageUp:   row = row < 0 ? 0 : row - page; break;
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Space:
        if (current.isValid()) {  // choose the row under the cursor
            list_->selectionModel()->select(current, QItemSelectionModel::ClearAndSelect);
        }
        return true;
    default:
        return false;
    }
    row = std::clamp(row, 0, rows - 1);
    const QModelIndex target = model_->index(row);
    list_->selectionModel()->setCurrentIndex(target, QItemSelectionModel::NoUpdate);  // move, don't choose
    list_->scrollTo(target);
    list_->viewport()->update();
    return true;
}

void VaultScreen::refreshListTabs() {
    for (const ListTabParts& parts : listTabParts_) {
        const bool active = parts.button->isChecked();
        parts.icon->setPixmap(iconPixmap(parts.iconName, QColor(active ? palette::kColorCyan : palette::kTextSecondary), 18));
        for (QLabel* label : {parts.text, parts.badge}) {
            label->setProperty("active", active);
            label->style()->unpolish(label);
            label->style()->polish(label);
        }
        parts.button->graphicsEffect()->setEnabled(active);
    }
    fitListTabs();  // the chosen tab may have changed which tabs show their names
}

void VaultScreen::fitListTabs() {
    if (listTabBar_ == nullptr || listTabParts_.empty()) {
        return;
    }
    const auto* row = static_cast<QHBoxLayout*>(listTabBar_->layout());
    const int available = listTabBar_->width() - sortButton_->width() - row->spacing() * 3;
    for (int level = 0; level <= 3; ++level) {
        int total = 0;
        for (std::size_t i = 0; i < listTabParts_.size(); ++i) {
            const ListTabParts& parts = listTabParts_[i];
            const bool active = parts.button->isChecked();
            const bool counted = i != 2;  // Recent shows no count
            const bool iconOnly = level >= 3 && !active;
            parts.icon->setVisible(level < 1 || iconOnly);
            parts.badge->setVisible(counted && level < 2);
            parts.text->setVisible(!iconOnly);
            parts.button->setToolTip(iconOnly || level >= 2 ? QString(parts.text->text())
                                     : i == 2 ? QString("Items you copied, revealed or opened, most recent first")
                                              : QString());
            parts.button->layout()->invalidate();
            const int width = parts.button->layout()->sizeHint().width();
            parts.button->setFixedWidth(width);
            total += width;
        }
        if (total <= available) {
            return;
        }
    }
}

void VaultScreen::placeSearchExtras() {
    const int h = search_->height();
    searchIcon_->setGeometry(14, (h - 20) / 2, 20, 20);
    // The key-cap sits at the right end; while there is text, the clear button takes its place.
    const bool showKeycap = search_->text().isEmpty();
    searchKeycap_->setVisible(showKeycap);
    searchKeycap_->adjustSize();
    const QSize cap = searchKeycap_->sizeHint();
    searchKeycap_->setGeometry(search_->width() - cap.width() - 9, (h - cap.height()) / 2, cap.width(), cap.height());
    search_->setTextMargins(0, 0, showKeycap ? cap.width() + 8 : 0, 0);
}

void VaultScreen::fitListToWholeRows() {
    const int row = std::max(1, list_->sizeHintForRow(0) > 0 ? list_->sizeHintForRow(0) : 72);
    const int space = listHolder_->height();
    list_->setFixedHeight(std::max(row, (space / row) * row));
}

bool VaultScreen::eventFilter(QObject* watched, QEvent* event) {
    // Watched widgets get events while this screen is still being built (e.g. when a layout is
    // set on the tab row), before the list exists: nothing to do until it does.
    if (list_ == nullptr) {
        return QWidget::eventFilter(watched, event);
    }
    if (watched == list_ && event->type() == QEvent::KeyPress && handleListKey(static_cast<QKeyEvent*>(event))) {
        return true;
    }
    if (event->type() == QEvent::Resize) {
        if (watched == listTabBar_) {
            fitListTabs();
        } else if (watched == search_) {
            placeSearchExtras();
        } else if (watched == listHolder_) {
            fitListToWholeRows();
        }
    }
    // The row's star and "..." light up under the mouse: repaint as it moves along a row.
    if (watched == list_->viewport() && (event->type() == QEvent::MouseMove || event->type() == QEvent::Leave)) {
        list_->viewport()->update();
    }
    return QWidget::eventFilter(watched, event);
}

const core::Entry* VaultScreen::findEntry(std::int64_t id) const {
    if (vault_ == nullptr || id == 0) {
        return nullptr;
    }
    for (const auto& e : vault_->entries) {
        if (e.id == id) {
            return &e;
        }
    }
    return nullptr;
}

const core::Category* VaultScreen::findCategory(std::int64_t id) const {
    if (vault_ == nullptr) {
        return nullptr;
    }
    for (const auto& c : vault_->categories) {
        if (c.id == id) {
            return &c;
        }
    }
    return nullptr;
}

QString VaultScreen::categoryName(std::optional<std::int64_t> id) const {
    const core::Category* category = id ? findCategory(*id) : nullptr;
    return category != nullptr ? QString::fromStdString(category->name) : QString();
}

QString VaultScreen::categoryIcon(std::optional<std::int64_t> id) const {
    const core::Category* category = id ? findCategory(*id) : nullptr;
    return category != nullptr ? QString::fromStdString(category->icon) : QString();
}

}  // namespace vault::ui
