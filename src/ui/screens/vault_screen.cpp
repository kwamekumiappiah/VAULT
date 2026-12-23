#include "ui/screens/vault_screen.h"
#include "ui/text.h"

#include <tuple>
#include <QPointer>
#include <map>
#include <QAction>
#include <QActionGroup>
#include <QHash>
#include <QToolTip>
#include <QTimer>
#include <QStyleOptionViewItem>
#include <QScrollBar>
#include <QPropertyAnimation>
#include <QPainter>
#include <QMouseEvent>
#include <QApplication>
#include <QButtonGroup>
#include <QColor>
#include <QCursor>
#include <QDateTime>
#include <QLocale>
#include <QDesktopServices>
#include <QEvent>
#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QHBoxLayout>
#include <QVariantAnimation>
#include <QGridLayout>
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
#include <functional>
#include <algorithm>
#include <string>
#include <utility>

#include "core/command_search.h"
#include "core/categories.h"
#include "core/entry_edit.h"
#include "core/password_generator.h"
#include "core/search.h"
#include "core/url.h"
#include "core/vault_stats.h"
#include "ui/dialogs/category_dialog.h"
#include "ui/widgets/halo_label.h"
#include "ui/widgets/filter_dropdown.h"
#include "ui/widgets/search_options.h"
#include "ui/screens/generator_page.h"
#include "ui/screens/settings_page.h"
#include "ui/dialogs/confirm_dialog.h"
#include "ui/dialogs/delete_category_dialog.h"
#include "ui/dialogs/delete_item_dialog.h"
#include "ui/dialogs/item_picker.h"
#include "ui/entry_list_model.h"
#include "ui/icons.h"
#include "ui/layout_metrics.h"
#include "ui/glass.h"
#include "ui/motion.h"
#include "ui/painting.h"
#include "ui/palette.h"
#include "ui/services/site_icon_service.h"
#include "ui/theme.h"
#include "ui/widgets/security_tab.h"
#include "ui/widgets/activity_tab.h"
#include "ui/widgets/entry_detail.h"
#include "ui/widgets/selection_panel.h"
#include "ui/screens/security_page.h"
#include "ui/widgets/dashboard_cards.h"
#include "ui/generator_support.h"
#include "ui/widgets/detail_welcome.h"
#include "ui/widgets/entry_editor.h"
#include "ui/widgets/entry_row_delegate.h"
#include "ui/widgets/overlay_scroll_bar.h"
#include "ui/widgets/sidebar.h"

namespace vault::ui {

namespace {

constexpr int kUndoMs = 8000;  // how long Undo is offered after deleting an item
constexpr int kRecentSearches = 5;  // how many recent searches are offered

constexpr int kDashboardWidth = 320;
constexpr int kShowDashboardFrom = 1110;  // narrower than this: the dashboard column hides
                                          // (the sidebar is not part of this screen; see AppWindow)

QFrame* makeCard(QWidget* parent) {
    auto* card = new QFrame(parent);
    card->setObjectName("card");
    return card;
}

}  // namespace

VaultScreen::VaultScreen(QWidget* parent) : QWidget(parent) {
    // --- Sidebar (logo, filters, status card) ---
    sidebar_ = new Sidebar(this);

    // --- "My Vault" strip: sits right on the banner (painted behind it by the window) ---
    auto* header = new QWidget(this);
    header->setObjectName("pageHeader");
    header->setFixedHeight(layout::kHeroHeight);

    auto* pageTitle = new HaloLabel(Text::tr("My Vault"), header);
    pageTitle->setObjectName("pageTitle");
    auto* pageSubtitle = new HaloLabel(Text::tr("Welcome back."), header);
    pageSubtitle->setObjectName("pageSubtitle");
    pageTitle_ = pageTitle;
    pageSubtitle_ = pageSubtitle;

    auto* titles = new QVBoxLayout;
    titles->setSpacing(2);
    titles->addStretch();
    titles->addWidget(pageTitle);
    titles->addWidget(pageSubtitle);
    titles->addStretch();

    // Date and time, above the dashboard column (as in the design).
    clock_ = new QWidget(header);
    clock_->setFixedWidth(kDashboardWidth);
    auto* calendar = new QLabel(clock_);
    calendar->setPixmap(iconPixmap("calendar", QColor(palette::kColorSky), 22));
    clockDate_ = new HaloLabel(clock_);
    clockDate_->setObjectName("heroDate");
    clockTime_ = new HaloLabel(clock_);
    clockTime_->setObjectName("heroTime");
    auto* clockText = new QVBoxLayout;
    clockText->setSpacing(2);
    clockText->addStretch();
    clockText->addWidget(clockDate_);
    clockText->addWidget(clockTime_);
    clockText->addStretch();
    auto* clockLayout = new QHBoxLayout(clock_);
    clockLayout->setContentsMargins(20, 0, 0, 0);
    clockLayout->setSpacing(14);
    clockLayout->addWidget(calendar, 0, Qt::AlignVCenter);
    clockLayout->addLayout(clockText);
    clockLayout->addStretch();
    updateClock();
    auto* clockTimer = new QTimer(this);
    clockTimer->setInterval(1000);  // checks each second, changes text once a minute
    connect(clockTimer, &QTimer::timeout, this, &VaultScreen::updateClock);
    clockTimer->start();

    auto* headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(16, 0, 0, layout::kGap);
    headerLayout->setSpacing(layout::kGap);
    headerLayout->addLayout(titles, 1);
    headerLayout->addWidget(clock_);

    // --- List card: tabs + sort, search + filter, list, footer ---
    auto* listCard = new QFrame(this);
    listCard->setObjectName("listCard");
    listCard_ = listCard;
    makeGlass(listCard);
    listCard->setMinimumWidth(340);

    listTabBar_ = new QWidget(listCard);
    QWidget* tabBar = listTabBar_;
    tabBar->installEventFilter(this);  // the tabs refit when the card's width changes
    auto* tabRow = new QHBoxLayout(tabBar);
    tabRowLayout_ = tabRow;
    tabRow->setContentsMargins(0, 0, 0, 0);
    tabRow->setSpacing(6);
    listTabs_ = new QButtonGroup(this);
    struct TabSpec { QString text; const char* icon; bool counted; };
    const TabSpec tabSpecs[] = {{Text::tr("All Credentials"), "list", true}, {Text::tr("Favorites"), "star", true}, {Text::tr("Recent"), "clock", false}};
    for (int i = 0; i < 3; ++i) {
        // A pill: [icon] Name [count]. The labels let clicks through to the button.
        ListTabParts parts;
        parts.iconName = tabSpecs[i].icon;
        parts.button = new QPushButton(tabBar);
        parts.button->setObjectName("listTab");
        parts.button->setFocusPolicy(Qt::TabFocus);  // a click doesn't leave a focus ring; Tab still reaches it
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
        listTabs_->addButton(parts.button, i);
        tabRow->addWidget(parts.button);
        listTabParts_.push_back(parts);
    }
    listTabs_->button(0)->setChecked(true);
    tabRow->addStretch();
    // The chosen tab's blue pill is one widget behind the tabs that slides to the chosen tab
    // (the tabs themselves stay see-through when chosen). Its glow travels with it.
    tabHighlight_ = new QWidget(tabBar);
    tabHighlight_->setObjectName("tabHighlight");
    tabHighlight_->setAttribute(Qt::WA_StyledBackground);
    tabHighlight_->setAttribute(Qt::WA_TransparentForMouseEvents);
    auto* tabGlow = new QGraphicsDropShadowEffect(tabHighlight_);
    tabGlow->setColor(glass::tint(palette::kColorPrimary, 0.45));  // a soft halo, like the panels' glow
    tabGlow->setBlurRadius(16);
    tabGlow->setOffset(0, 0);
    tabHighlight_->setGraphicsEffect(tabGlow);
    tabHighlight_->lower();
    tabSlide_ = new QPropertyAnimation(tabHighlight_, "geometry", this);
    tabSlide_->setDuration(motion::kNormal);
    tabSlide_->setEasingCurve(motion::easing());

    sortButton_ = new QToolButton(listCard);
    sortButton_->setObjectName("listTool");
    sortButton_->setIcon(icon("arrow-up-down", QColor(palette::kTextPrimary), 18));
    sortButton_->setIconSize(QSize(18, 18));
    sortButton_->setFixedSize(44, 44);
    sortButton_->setPopupMode(QToolButton::InstantPopup);
    sortButton_->setCursor(Qt::PointingHandCursor);
    auto* sortMenu = new QMenu(sortButton_);
    auto* sortGroup = new QActionGroup(sortMenu);
    struct SortSpec { QString text; core::SortOrder order; };
    const SortSpec sorts[] = {{Text::tr("My order"), core::SortOrder::Custom},
                              {Text::tr("Name (A to Z)"), core::SortOrder::NameAscending},
                              {Text::tr("Name (Z to A)"), core::SortOrder::NameDescending},
                              {Text::tr("Recently updated"), core::SortOrder::RecentlyUpdated},
                              {Text::tr("Recently added"), core::SortOrder::RecentlyAdded}};
    for (const SortSpec& spec : sorts) {
        QAction* action = sortMenu->addAction(spec.text);
        action->setCheckable(true);
        sortGroup->addAction(action);
        sortActions_.push_back(action);
        const core::SortOrder order = spec.order;
        connect(action, &QAction::triggered, this, [this, order] {
            setSortOrder(order);
            applyFilter();
        });
        if (spec.order == core::SortOrder::Custom) {
            sortMenu->addSeparator();  // your own order, then the automatic ones
        }
    }
    sortButton_->setMenu(sortMenu);
    setSortOrder(sort_);
    tabRow->addWidget(sortButton_);
    newButton_ = new QToolButton(listCard);
    newButton_->setObjectName("newItem");
    newButton_->setIcon(icon("plus", QColor(palette::kTextOnAccent), 20));
    newButton_->setIconSize(QSize(20, 20));
    newButton_->setFixedSize(44, 44);
    newButton_->setCursor(Qt::PointingHandCursor);
    newButton_->setToolTip(Text::tr("New credential (Ctrl+N)"));
    newButton_->setAccessibleName(Text::tr("New credential"));
    connect(newButton_, &QToolButton::clicked, this, &VaultScreen::startNewItem);
    tabRow->addWidget(newButton_);

    search_ = new QLineEdit(listCard);
    search_->setObjectName("listSearch");
    search_->setPlaceholderText(Text::tr("Search credentials...   (Ctrl+F)"));  // like the top box's (Ctrl+K)
    search_->setToolTip(Text::tr("Searches titles, descriptions, websites, usernames, tags, categories and notes "
                        "(never passwords).\nFilters (the chips below write them for you): tag:work,home  "
                        "cat:finance  site:example  is:fav  no:password  no:website  no:category  "
                        "in:notes  -word"));
    search_->installEventFilter(this);  // focus and Esc: the recent searches
    search_->setClearButtonEnabled(true);
    search_->setFixedHeight(44);
    // The sliders button at the end of the box opens "Search options" (Gmail-style).
    optionsAction_ = search_->addAction(icon("sliders-horizontal", QColor(palette::kTextSecondary), 16),
                                        QLineEdit::TrailingPosition);
    optionsAction_->setToolTip(Text::tr("Search options"));
    connect(optionsAction_, &QAction::triggered, this, &VaultScreen::openSearchOptions);
    searchIcon_ = new QLabel(search_);  // a 20 px icon (a QLineEdit action would shrink it to 16)
    searchIcon_->setPixmap(iconPixmap("search", QColor(palette::kTextSecondary), 20));
    searchIcon_->setAttribute(Qt::WA_TransparentForMouseEvents);
    search_->installEventFilter(this);  // keeps the icon in place on resize
    connect(search_, &QLineEdit::textChanged, this, [this] { placeSearchExtras(); });

    auto* searchRow = new QHBoxLayout;
    searchRowLayout_ = searchRow;
    searchRow->setSpacing(12);
    searchRow->addWidget(search_, 1);

    model_ = new EntryListModel(this);
    listStack_ = new QStackedWidget(listCard);
    listHolder_ = new QWidget(listStack_);
    list_ = new QListView(listHolder_);
    list_->setObjectName("entryList");
    list_->setModel(model_);
    list_->setSelectionMode(QAbstractItemView::ExtendedSelection);  // Ctrl+click, Shift+click, Ctrl+A (X1)
    list_->setUniformItemSizes(false);  // section headings in a grouped search are shorter than rows
    list_->setMouseTracking(true);  // the star and "..." light up under the mouse
    list_->viewport()->installEventFilter(this);
    list_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);  // rows always fit the card's width
    list_->setResizeMode(QListView::Adjust);                      // re-lay rows out when the list resizes
    // The scrollbar floats in the card's right padding, beside the rows (never over them).
    new OverlayScrollBar(list_, listCard);
    auto* rowDelegate = new EntryRowDelegate(list_);
    rowDelegate_ = rowDelegate;
    list_->setItemDelegate(rowDelegate);
    undoTimer_ = new QTimer(this);
    undoTimer_->setSingleShot(true);
    connect(undoTimer_, &QTimer::timeout, this, &VaultScreen::forgetUndo);
    dragScroll_ = new QTimer(this);
    dragScroll_->setInterval(16);
    connect(dragScroll_, &QTimer::timeout, this, [this] { updateDrag(lastDragPos_); });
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
    auto* searchBlock = new QVBoxLayout;  // the search row with its chips right under it
    searchBlock->setSpacing(0);
    searchBlock->addLayout(searchRow);
    topRows->addLayout(searchBlock);

    // The filter chips (Gmail-style), always under the search box. They write into the search
    // text and show what it filters by; see syncFilterChips().
    filterBar_ = new FilterBar(listCard);
    searchBlock->addSpacing(10);
    searchBlock->addWidget(filterBar_);
    connect(filterBar_, &FilterBar::chipClicked, this, &VaultScreen::openFilterChip);
    connect(filterBar_, &FilterBar::chipCleared, this, &VaultScreen::clearFilterChip);
    connect(filterBar_, &FilterBar::clearAllClicked, this, [this] {
        setSearchText(QString::fromStdString(core::without_filters(search_->text().toStdString())));
    });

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
        const QRect pillWas = tabHighlight_->geometry();
        refreshListTabs();  // may re-fit the tabs (and place the pill at once)
        tabHighlight_->setGeometry(pillWas);
        moveTabHighlight(true);
        applyFilter();
    });
    refreshListTabs();
    connect(rowDelegate, &EntryRowDelegate::favoriteToggled, this, &VaultScreen::toggleFavorite);
    connect(rowDelegate, &EntryRowDelegate::menuRequested, this, &VaultScreen::showRowMenu);

    // --- Detail card ---
    QFrame* detailCard = makeCard(this);
    detailCard->setObjectName("detailCard");
    detailCard_ = detailCard;
    makeGlass(detailCard);
    detailCard->setMinimumWidth(380);
    detailStack_ = new QStackedWidget(detailCard);
    detail_ = new EntryDetail(detailStack_);
    editor_ = new EntryEditor(detailStack_);
    selectionPanel_ = new SelectionPanel(detailStack_);
    detailStack_->addWidget(detail_);
    detailStack_->addWidget(editor_);
    detailStack_->addWidget(selectionPanel_);
    connect(selectionPanel_, &SelectionPanel::moveRequested, this, &VaultScreen::moveSelected);
    connect(selectionPanel_, &SelectionPanel::favoriteRequested, this, &VaultScreen::favoriteSelected);
    connect(selectionPanel_, &SelectionPanel::deleteRequested, this, &VaultScreen::deleteSelected);
    connect(selectionPanel_, &SelectionPanel::clearRequested, this, [this] {
        list_->selectionModel()->clearSelection();
        focusList();
    });
    auto* detailLayout = new QVBoxLayout(detailCard);
    detailLayout->setContentsMargins(0, 0, 0, 0);
    detailLayout->addWidget(detailStack_);

    // --- Dashboard column (R4): Vault Health, Quick Actions, Insights ---
    dashboard_ = new QWidget(this);
    dashboard_->setFixedWidth(kDashboardWidth);
    auto* dashboardLayout = new QVBoxLayout(dashboard_);
    dashboardLayout->setContentsMargins(0, 0, 0, 0);
    dashboardLayout->setSpacing(16);
    healthCard_ = new VaultHealthCard;
    quickCard_ = new QuickActionsCard;
    insightsCard_ = new InsightsCard;
    for (const auto& [content, stretch] : {std::pair<QWidget*, int>{healthCard_, 5}, {quickCard_, 3}, {insightsCard_, 3}}) {
        QFrame* card = makeCard(dashboard_);
        makeGlass(card);
        auto* cardLayout = new QVBoxLayout(card);
        cardLayout->setContentsMargins(0, 0, 0, 0);
        content->setParent(card);
        cardLayout->addWidget(content);
        dashboardCards_.push_back(card);
        dashboardLayout->addWidget(card, stretch);
    }
    connect(healthCard_, &VaultHealthCard::issuesRequested, this, [this] { openSecurity(); });
    connect(quickCard_, &QuickActionsCard::addRequested, this, &VaultScreen::startNewItem);
    connect(quickCard_, &QuickActionsCard::generateRequested, this,
            [this] { sidebar_->select(SidebarSelection{SidebarSelection::Kind::Generator, 0}); });
    connect(quickCard_, &QuickActionsCard::securityRequested, this, [this] { openSecurity(); });
    connect(quickCard_, &QuickActionsCard::lockRequested, this, &VaultScreen::lockRequested);
    connect(insightsCard_, &InsightsCard::reviewRequested, this, &VaultScreen::review);
    connect(insightsCard_, &InsightsCard::securityRequested, this, [this] { openSecurity(); });
    auditTimer_ = new QTimer(this);
    auditTimer_->setInterval(10);
    connect(auditTimer_, &QTimer::timeout, this, &VaultScreen::auditStep);
    // Website icons (W2): the list redraws as they arrive; each one is saved in the vault.
    if (SiteIconService* icons = SiteIconService::instance()) {
        connect(icons, &SiteIconService::iconsChanged, this, [this] { list_->viewport()->update(); });
        connect(icons, &SiteIconService::iconFetched, this, [this](const core::site_icon::SiteIcon& icon) {
            if (session_ == nullptr || !session_->is_unlocked() || !applied_ || !applied_->show_website_icons) {
                return;
            }
            core::site_icon::SiteIcon keep = icon;
            if (keep.png.empty()) {
                // A daily check found nothing usable: the icon VAULT already has stays.
                const auto& stored = session_->site_icons();
                const auto old = stored.find(keep.host);
                if (old != stored.end()) {
                    keep.png = old->second.png;
                }
            }
            static_cast<void>(session_->save_site_icon(keep));  // replaces the old one; not saved = asked again next time
        });
        connect(icons, &SiteIconService::bannerFetched, this, [this](const core::site_icon::SiteBanner& banner) {
            if (session_ == nullptr || !session_->is_unlocked() || !applied_ || !applied_->show_website_icons) {
                return;
            }
            core::site_icon::SiteBanner keep = banner;
            if (keep.jpeg.empty()) {
                // A daily check found nothing usable: the banner VAULT already has stays.
                const auto& stored = session_->site_banners();
                const auto old = stored.find(keep.host);
                if (old != stored.end()) {
                    keep.jpeg = old->second.jpeg;
                }
            }
            static_cast<void>(session_->save_site_banner(keep));
        });
    }

    // --- Assemble: the "My Vault" strip across the top, then list | detail | dashboard, all
    // with the same top and bottom (the sidebar is placed beside this screen by AppWindow) ---
    pages_ = new QStackedWidget(this);
    vaultPage_ = new QWidget(pages_);
    auto* columns = new QHBoxLayout(vaultPage_);
    columns->setContentsMargins(0, 0, 0, 0);
    columns->setSpacing(layout::kGap);
    listCard->setParent(vaultPage_);
    detailCard->setParent(vaultPage_);
    dashboard_->setParent(vaultPage_);
    columns->addWidget(listCard, 5);
    columns->addWidget(detailCard, 6);
    columns->addWidget(dashboard_);
    pages_->addWidget(vaultPage_);
    // The Password Generator page: the same three columns, in place of these.
    generator_ = new GeneratorPage(pages_);
    pages_->addWidget(generator_);
    // The Settings page: the same three columns again.
    settings_ = new SettingsPage(pages_);
    pages_->addWidget(settings_);
    // The Security Center (R5).
    security_ = new SecurityPage(pages_);
    pages_->addWidget(security_);
    connect(security_, &SecurityPage::reviewRequested, this, &VaultScreen::review);
    connect(security_, &SecurityPage::changeMasterRequested, this, &VaultScreen::changeMasterPasswordRequested);
    connect(security_, &SecurityPage::recoveryKeyRequested, this, &VaultScreen::recoveryKeyRequested);
    connect(security_, &SecurityPage::generatorRequested, this,
            [this] { sidebar_->select(SidebarSelection{SidebarSelection::Kind::Generator, 0}); });
    connect(security_, &SecurityPage::settingsRequested, this, [this] {
        sidebar_->select(SidebarSelection{SidebarSelection::Kind::Settings, 0});
        settings_->showSecuritySection();
    });
    connect(generator_, &GeneratorPage::copyRequested, this,
            [this](const QString& password) { emit copyRequested(password, true, Text::tr("Password")); });
    connect(generator_, &GeneratorPage::saveRequested, this, &VaultScreen::startNewItemWith);
    connect(generator_, &GeneratorPage::updateRequested, this, &VaultScreen::updateItemWith);
    connect(generator_, &GeneratorPage::pickUsed, this, &VaultScreen::returnToEditor);
    connect(generator_, &GeneratorPage::pickCancelled, this, [this] { returnToEditor(QString()); });

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(layout::kEdge, 0, layout::kEdge, layout::kEdge);
    layout->setSpacing(0);
    layout->addWidget(header);
    layout->addWidget(pages_, 1);

    // The banner follows the cards as the window changes size.
    listCard->installEventFilter(this);
    dashboard_->installEventFilter(this);

    // --- Wiring ---
    connect(sidebar_, &Sidebar::selectionChanged, this, &VaultScreen::applySelection);
    connect(sidebar_, &Sidebar::addCategoryRequested, this, &VaultScreen::addCategory);
    connect(sidebar_, &Sidebar::renameCategoryRequested, this, &VaultScreen::renameCategory);
    connect(sidebar_, &Sidebar::deleteCategoryRequested, this, &VaultScreen::deleteCategory);
    connect(sidebar_, &Sidebar::moveCategoryRequested, this, &VaultScreen::moveCategory);
    connect(sidebar_, &Sidebar::lockRequested, this, &VaultScreen::lockRequested);
    connect(sidebar_, &Sidebar::quitRequested, this, &VaultScreen::quitRequested);
    connect(search_, &QLineEdit::textChanged, this, &VaultScreen::onSearchTextChanged);
    connect(search_, &QLineEdit::returnPressed, this, &VaultScreen::rememberSearch);
    // The detail follows the chosen (selected) row, not the keyboard cursor: see handleListKey().
    connect(list_->selectionModel(), &QItemSelectionModel::selectionChanged, this, &VaultScreen::onEntrySelectionChanged);
    list_->installEventFilter(this);  // arrow keys move the cursor only

    connect(detail_, &EntryDetail::copyUsernameRequested, this, [this] { copyField(detail_->shownId(), "username"); });
    connect(detail_, &EntryDetail::copyPasswordRequested, this, [this] { copyField(detail_->shownId(), "password"); });
    connect(detail_, &EntryDetail::copyUrlRequested, this, [this] { copyField(detail_->shownId(), "url"); });
    connect(detail_, &EntryDetail::openUrlRequested, this, [this] { openWebsite(detail_->shownId()); });
    connect(detail_, &EntryDetail::revealPasswordRequested, this, [this] { revealPassword(detail_->shownId()); });
    connect(detail_, &EntryDetail::favoriteToggleRequested, this, [this] { toggleFavorite(detail_->shownId()); });
    connect(detail_, &EntryDetail::editRequested, this, [this] { editEntry(detail_->shownId()); });
    connect(detail_, &EntryDetail::addTagRequested, this, [this] { editEntry(detail_->shownId(), true); });
    connect(detail_, &EntryDetail::deleteRequested, this, [this] { deleteEntry(detail_->shownId()); });
    // D1: the Security and Activity tabs.
    connect(detail_->securityTab(), &SecurityTab::openCredentialRequested, this, [this](std::int64_t id) {
        if (model_->rowOf(id) < 0) {
            showOnly("");  // it isn't in the list as filtered: All Items, no search
        }
        selectEntry(id);
    });
    connect(detail_->securityTab(), &SecurityTab::changePasswordRequested, this, [this] { editEntry(detail_->shownId()); });
    connect(detail_->activityTab(), &ActivityTab::revealOldPasswordRequested, this, [this](std::size_t index) {
        revealOldPassword(detail_->shownId(), index, false);
    });
    connect(detail_->activityTab(), &ActivityTab::copyOldPasswordRequested, this, [this](std::size_t index) {
        revealOldPassword(detail_->shownId(), index, true);
    });
    connect(detail_->activityTab(), &ActivityTab::clearHistoryRequested, this, [this] { clearHistory(detail_->shownId()); });
    connect(detail_->welcome(), &DetailWelcome::newItemRequested, this, &VaultScreen::startNewItem);
    connect(detail_->welcome(), &DetailWelcome::searchRequested, this, [this] {
        search_->setFocus();
        search_->selectAll();
    });
    connect(detail_->welcome(), &DetailWelcome::refreshWanted, this, &VaultScreen::updateWelcome);
    connect(detail_->welcome(), &DetailWelcome::itemRequested, this, [this](qint64 id) {
        if (vault_ != nullptr) {
            showSavedEntry(id, false);  // shows everything first if the list hides it
        }
    });
    connect(detail_->welcome(), &DetailWelcome::allTagsRequested, this,
            [this] { openFilterChip(FilterBar::Tags); });
    connect(detail_->welcome(), &DetailWelcome::tagRequested, this, [this](const QString& tag) {
        showOnly(core::set_filter("", "tag", {tag.toStdString()}, true));
    });
    connect(detail_->welcome(), &DetailWelcome::attentionRequested, this, [this](Attention what) {
        showOnly(what == Attention::WithoutPassword  ? "no:password"
                 : what == Attention::WithoutWebsite ? "no:website"
                                                     : "no:category");
    });
    connect(editor_, &EntryEditor::saveRequested, this, &VaultScreen::saveEditor);
    connect(editor_, &EntryEditor::cancelRequested, this, &VaultScreen::cancelEditor);
    connect(editor_, &EntryEditor::fullGeneratorRequested, this, &VaultScreen::openGeneratorForEditor);
    editor_->savedRulesSource = [this] { return generator_->savedRules(); };
    connect(generator_, &GeneratorPage::savedRulesChanged, this, &VaultScreen::savePresets);  // into the vault file
    editor_->madeUsed = [this](const std::string& password, const QString& shape, core::Strength strength,
                               const QString& title) {
        generator_->handOverMade(password, shape, strength, title);
        handOver_ = true;  // Recent Generations hears whether it gets saved
    };
    auto* newShortcut = new QShortcut(QKeySequence::New, this);
    connect(newShortcut, &QShortcut::activated, this, &VaultScreen::startNewItem);
    auto* editShortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_E), this);
    connect(editShortcut, &QShortcut::activated, this, [this] {
        if (!editorOpen_ && detail_->shownId() != 0) {
            editEntry(detail_->shownId());
        }
    });

    // Ctrl+Z puts back the last deleted item while Undo is offered. A text field with the focus
    // keeps Ctrl+Z for its own typing.
    auto* undoShortcut = new QShortcut(QKeySequence::Undo, this);
    connect(undoShortcut, &QShortcut::activated, this, &VaultScreen::undoDelete);

    auto* findShortcut = new QShortcut(QKeySequence::Find, this);
    connect(findShortcut, &QShortcut::activated, this, [this] {
        search_->setFocus();
        search_->selectAll();
    });
}

void VaultScreen::loadVault(core::VaultData* vault, core::VaultSession* session) {
    vault_ = vault;
    session_ = session;
    {
        std::vector<SavedRules> rules;
        for (const core::GeneratorPreset& preset : session_->presets()) {
            rules.push_back(fromPreset(preset));
        }
        generator_->setSavedRules(rules);  // the presets saved in this vault
    }
    settings_->setRecoveryKey(session_->has_recovery_key());
    sidebar_->clear();  // start from All Items
    sidebar_->setUnlockedAt(QTime::currentTime());
    {
        const QSignalBlocker blockSearch(search_);
        search_->clear();
    }
    sidebarFilter_ = core::EntryFilter{};
    if (SiteIconService* icons = SiteIconService::instance()) {
        icons->load(session_->site_icons(), session_->site_banners());  // kept in the vault (refreshVault asks for the rest)
    }
    refreshVault();
    startAudit();
}

void VaultScreen::clearSensitiveData() {
    const QSignalBlocker blockSearch(search_);
    generator_->stopPicking();
    generator_->clearSecrets();  // the shown password and Recent Generations
    editor_->clearAll();  // also a password typed but not saved
    editorOpen_ = false;
    editingId_ = 0;
    editorAnchorId_ = 0;
    detailStack_->setCurrentWidget(detail_);
    model_->clear();
    detail_->clear();
    detail_->welcome()->clear();  // no numbers left behind
    selectionPanel_->clear();     // no titles left behind either
    auditTimer_->stop();           // vault health: the key, the fingerprints and the results go
    auditKey_.wipe();
    checks_.clear();
    checkedDate_.clear();
    unreadable_.clear();
    passwordFlags_.reset();
    auditQueue_.clear();
    report_ = core::AuditReport{};
    masterStrength_.reset();
    healthCard_->clear();
    if (SiteIconService* icons = SiteIconService::instance()) {
        icons->clear();  // every download stops; no icon or site name stays in memory
    }
    insightsCard_->clear();
    security_->clear();
    forgetUndo();                  // a deleted item is not kept past a lock
    recentSearches_.clear();       // searches can hold sensitive words
    if (searchOptions_ != nullptr) {
        searchOptions_->dismiss();
        searchOptions_->clearFields();  // the words typed there too
    }
    hideSearchHistory();
    search_->clear();              // every filter lives in it: the chips reset with it
    if (filterDropdown_ != nullptr) {
        filterDropdown_->dismiss();  // its rows (tag names, counts) are removed
    }
    sidebar_->clear();
    vault_ = nullptr;
    session_ = nullptr;
    sidebarFilter_ = core::EntryFilter{};
    chipState_.clear();
    syncFilterChips();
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

std::vector<PaletteEntry> VaultScreen::paletteEntries(const QString& text) {
    std::vector<PaletteEntry> lines;
    if (vault_ == nullptr) {
        return lines;
    }
    const std::string typed = text.trimmed().toStdString();
    const core::SearchQuery query = core::parse_search(typed);
    // The letters to mark in `utf8`, as QString positions (a byte range -> QPoint(first, count)).
    auto marksIn = [&query](const std::string& utf8) {
        QList<QPoint> marks;
        for (const auto& range : core::highlight(utf8, query)) {
            const int first = static_cast<int>(QString::fromUtf8(utf8.data(), static_cast<qsizetype>(range.first)).size());
            const int last = static_cast<int>(QString::fromUtf8(utf8.data(), static_cast<qsizetype>(range.second)).size());
            marks.append(QPoint(first, last - first));
        }
        return marks;
    };

    // Items: the best matches first (typing something is needed: an empty box lists actions).
    constexpr std::size_t kMaxItems = 8;
    if (!query.empty()) {
        const auto ranked = core::search_entries(vault_->entries, vault_->categories, query);
        for (std::size_t i = 0; i < ranked.size() && i < kMaxItems; ++i) {
            const core::Entry& entry = vault_->entries[ranked[i].index];
            PaletteEntry line;
            line.kind = PaletteEntry::Kind::Item;
            line.title = QString::fromStdString(entry.title);
            line.marks = marksIn(entry.title);
            line.detail = EntryListModel::secondLineOf(entry);
            line.website = QString::fromStdString(entry.url);
            line.note = EntryListModel::foundInOf(entry, ranked[i].result);
            const std::int64_t id = entry.id;  // a copy: the entry may be gone when this runs
            line.run = [this, id] {
                if (vault_ != nullptr && findEntry(id) != nullptr) {
                    showSavedEntry(id, false);  // shows everything first if the list hides it
                    focusList();
                }
            };
            lines.push_back(std::move(line));
        }
    }

    // Everything else (S2): settings, pages, actions, security lists and tags. For an empty box,
    // the usual starting points; else the best few of each group, the best group first.
    struct Target {
        core::Command command;
        QString group;
        QString icon;
        QString hint;      // a shortcut, shown as a key ("Ctrl+N")
        QString subtitle;  // the second line
        bool start = false;  // listed for an empty box
        std::function<void()> run;
    };
    std::vector<Target> targets;
    auto target = [&targets](const QString& group, const QString& name, const QString& iconName, const QString& subtitle,
                             const QString& words, bool start, std::function<void()> run, const QString& hint = {}) {
        Target t;
        t.command = core::Command{name.toStdString(), subtitle.toStdString(), words.toStdString()};
        t.group = group;
        t.icon = iconName;
        t.hint = hint;
        t.subtitle = subtitle;
        t.start = start;
        t.run = std::move(run);
        targets.push_back(std::move(t));
    };
    const QString actions = Text::tr("Actions");
    const QString pages = Text::tr("Pages");
    target(actions, Text::tr("New credential"), "plus", {}, Text::tr("add create item login account entry"), true, [this] { startNewItem(); },
           Text::tr("Ctrl+N"));
    target(actions, Text::tr("Lock vault"), "lock", {}, Text::tr("close lock exit"), true, [this] { emit lockRequested(); }, Text::tr("Ctrl+L"));
    target(actions, Text::tr("Backup Vault"), "hard-drive", Text::tr("Save an encrypted copy, e.g. on a USB stick"), Text::tr("backup save copy usb"),
           false, [this] { emit settings_->backupRequested(); });
    target(actions, Text::tr("Restore Backup"), "cloud-upload", Text::tr("Replace this vault with a backup"), Text::tr("restore backup load"), false,
           [this] { emit settings_->restoreRequested(); });
    target(actions, Text::tr("Manage Backups"), "archive", Text::tr("Your backups, and undo a restore"), Text::tr("backups list undo switch back"),
           false, [this] { emit settings_->manageBackupsRequested(); });
    target(actions, Text::tr("Export Vault"), "external-link", Text::tr("A CSV file for another password manager"), Text::tr("export csv save download"),
           false, [this] { emit settings_->exportRequested(); });
    target(actions, Text::tr("Import Data"), "import", Text::tr("From Chrome, Bitwarden, 1Password and others"),
           Text::tr("import csv chrome firefox edge bitwarden 1password lastpass keepass proton move"), false,
           [this] { emit settings_->importRequested(); });
    target(actions, Text::tr("Change master password"), "lock", Text::tr("Asks for the current one first"), Text::tr("main password change"),
           false, [this] { emit changeMasterPasswordRequested(); });
    target(actions, Text::tr("Set up or replace recovery key"), "life-buoy", Text::tr("A code that opens the vault if you forget the password"),
           Text::tr("forgot forgotten lost reset code recovery"), false, [this] { emit recoveryKeyRequested(); });
    if (!search_->text().isEmpty()) {
        target(actions, Text::tr("Clear search and filters"), "x", {}, "reset", true, [this] { search_->clear(); });
    }

    target(pages, Text::tr("Security Center"), "shield-check", Text::tr("Score, checks and recommendations"),
           Text::tr("security score health audit check weak reused"), true, [this] { openSecurity(); });
    target(pages, Text::tr("Password Generator"), "zap", Text::tr("Make a strong password, passphrase or PIN"),
           Text::tr("generate random passphrase pin new password"), true,
           [this] { sidebar_->select({SidebarSelection::Kind::Generator, 0}); });
    target(pages, Text::tr("Settings"), "settings", Text::tr("Every setting, page by page"), Text::tr("preferences options configure"), true,
           [this] { sidebar_->select({SidebarSelection::Kind::Settings, 0}); });
    for (const SettingsPage::SectionTarget& section : SettingsPage::sections()) {
        const int index = section.index;
        target(pages, QString(Text::tr("Settings: %1")).arg(section.name), section.icon, section.about, Text::tr("settings preferences"),
               false, [this, index] {
                   sidebar_->select({SidebarSelection::Kind::Settings, 0});
                   settings_->showSectionAt(index);
               });
    }
    target(pages, Text::tr("All Credentials"), "layout-grid", {}, Text::tr("everything list items"), true, [this] {
        sidebar_->selectAllItems();
        listTabs_->button(0)->click();
    });
    target(pages, Text::tr("Favorites"), "star", {}, Text::tr("starred favourites"), true, [this] { listTabs_->button(1)->click(); });
    target(pages, Text::tr("Recent"), "clock", {}, Text::tr("recently used last"), true, [this] { listTabs_->button(2)->click(); });
    for (const core::Category& category : vault_->categories) {
        const qlonglong id = category.id;
        target(pages, QString::fromStdString(category.name), QString::fromStdString(category.icon), Text::tr("Category"),
               Text::tr("category folder go to"), true, [this, id] { sidebar_->select({SidebarSelection::Kind::Category, id}); });
    }

    if (!query.empty()) {  // the rest only when something is typed
        for (const SettingsPage::SearchTarget& setting : settings_->searchTargets()) {
            const int section = setting.section;
            QPointer<QWidget> row(setting.row);
            Target t;
            const std::string words = setting.words.toStdString() + " " + setting.hint.toStdString();
            t.command = core::Command{setting.title.toStdString(), setting.sectionName.toStdString(), words};
            t.group = Text::tr("Settings");
            t.icon = setting.icon;
            t.subtitle = setting.sectionName;
            t.run = [this, section, row] {
                sidebar_->select({SidebarSelection::Kind::Settings, 0});
                if (!row.isNull()) {
                    settings_->showSetting(section, row);
                }
            };
            targets.push_back(std::move(t));
        }

        // Security lists (what the check found), with how many.
        const auto count = [](std::size_t n) {
            return credentialsCount(static_cast<qsizetype>(n));
        };
        std::size_t reusedCount = 0;
        for (const auto& group : report_.reused) {
            reusedCount += group.size();
        }
        for (const auto& [name, icon, filter, words, n] :
             {std::tuple{Text::tr("Weak passwords"), "shield-exclamation-point", "is:weak", Text::tr("weak bad insecure easy"), report_.weak.size()},
              std::tuple{Text::tr("Fair passwords"), "shield-half", "is:fair", Text::tr("fair medium"), report_.fair.size()},
              std::tuple{Text::tr("Reused passwords"), "repeat", "is:reused", Text::tr("reused same duplicate shared"), reusedCount},
              std::tuple{Text::tr("Old passwords"), "clock", "is:old", Text::tr("old year aged change"), report_.old.size()},
              std::tuple{Text::tr("Credentials without a password"), "key-round", "no:password", Text::tr("missing empty no password"),
                         report_.no_password.size()},
              std::tuple{Text::tr("Credentials without a website"), "globe", "no:website", Text::tr("missing no website url"),
                         report_.no_website.size()}}) {
            const std::string text = filter;
            target(Text::tr("Security"), name, icon, count(n), words, false, [this, text] { review(QString::fromStdString(text)); });
        }

        // Tags, with how many credentials have each.
        std::map<std::string, std::size_t> tags;
        for (const core::Entry& entry : vault_->entries) {
            for (const std::string& tag : entry.tags) {
                ++tags[tag];
            }
        }
        for (const auto& [tag, n] : tags) {
            const std::string filter = core::set_filter("", "tag", {tag}, true);
            target(Text::tr("Tags"), QString(Text::tr("Tag: %1")).arg(QString::fromStdString(tag)), "tag", count(n), Text::tr("tag label"), false,
                   [this, filter] { showOnly(filter); });
        }
    }

    auto lineOf = [](const Target& t) {
        PaletteEntry line;
        line.title = QString::fromStdString(t.command.name);
        line.icon = t.icon;
        line.detail = t.hint;
        line.subtitle = t.subtitle;
        line.group = t.group;
        line.run = t.run;
        return line;
    };
    if (query.empty()) {
        for (const Target& t : targets) {
            if (t.start) {
                lines.push_back(lineOf(t));
            }
        }
    } else {
        std::vector<core::Command> commands;
        commands.reserve(targets.size());
        for (const Target& t : targets) {
            commands.push_back(t.command);
        }
        // The best few of each group, the groups in the order of their best match.
        constexpr std::size_t kPerGroup = 4;
        std::vector<QString> order;
        std::map<QString, std::vector<PaletteEntry>> grouped;
        for (const core::CommandMatch& match : core::search_commands(commands, typed)) {
            const Target& t = targets[match.index];
            std::vector<PaletteEntry>& group = grouped[t.group];
            if (group.empty()) {
                order.push_back(t.group);
            }
            if (group.size() < kPerGroup) {
                PaletteEntry line = lineOf(t);
                const std::string& name = t.command.name;
                for (const auto& range : match.marks) {
                    const int first = static_cast<int>(QString::fromUtf8(name.data(), static_cast<qsizetype>(range.first)).size());
                    const int last = static_cast<int>(QString::fromUtf8(name.data(), static_cast<qsizetype>(range.second)).size());
                    line.marks.append(QPoint(first, last - first));
                }
                group.push_back(std::move(line));
            }
        }
        for (const QString& group : order) {
            for (PaletteEntry& line : grouped[group]) {
                lines.push_back(std::move(line));
            }
        }
    }
    if (!typed.empty()) {
        // Always offered, last: the same search in the list, with every result and the filters.
        PaletteEntry line;
        line.title = QString(Text::tr("Show all results for “%1”")).arg(text.trimmed());
        line.icon = "search";
        line.detail = Text::tr("List");
        const QString words = text.trimmed();
        line.run = [this, words] {
            setGlobalSearch(words);
            focusList();
        };
        lines.push_back(std::move(line));
    }
    return lines;
}

void VaultScreen::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    const bool wide = event->size().width() >= kShowDashboardFrom;
    dashboard_->setVisible(wide);
    generator_->setRightColumnVisible(wide);
    settings_->setRightColumnVisible(wide);
    clock_->setVisible(wide);
}

QList<QWidget*> VaultScreen::glassPanels() const {
    QList<QWidget*> panels{listCard_, detailCard_};
    panels.append(dashboardCards_);
    panels.append(generator_->glassPanels());
    panels.append(settings_->glassPanels());
    panels.append(security_->glassPanels());
    return panels;
}

QRect VaultScreen::bannerArea() const {
    // Across the list and detail cards, fading out before the date and the dashboard column
    // (so they sit on the dark sky, as in the design).
    const QPoint list = listCard_->mapTo(this, QPoint(0, 0));  // the cards sit inside the pages
    const int bottom = list.y() + 40;  // a little way behind the cards' tops, fading out
    const int right = detailCard_->mapTo(this, QPoint(detailCard_->width(), 0)).x() + 60;
    return QRect(QPoint(list.x() - 40, 0), QPoint(std::min(right, width() - 1), bottom));
}

void VaultScreen::updateClock() {
    const QDateTime now = QDateTime::currentDateTime();
    const QString date = QLocale().toString(now.date(), Text::tr("ddd, MMM d, yyyy"));
    const QString time = QLocale().toString(now.time(), QLocale::ShortFormat);
    if (clockDate_->text() != date) {
        clockDate_->setText(date);
    }
    if (clockTime_->text() != time) {
        clockTime_->setText(time);
    }
}

void VaultScreen::applySelection(const SidebarSelection& selection) {
    using Kind = SidebarSelection::Kind;
    if (selection.kind == Kind::Generator) {
        showPage(Page::Generator);
        return;
    }
    if (selection.kind == Kind::Settings) {
        showPage(Page::Settings);
        return;
    }
    if (selection.kind == Kind::Security) {
        showPage(Page::Security);
        showSecurityState();  // filled once shown, so the gauge and the chart animate in
        return;
    }
    showPage(Page::Vault);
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
        if (saved(session_->save_category(vault_->categories.back()))) {  // added last, in the file too
            refreshVault();
        }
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
        if (const core::Category* renamed = findCategory(categoryId);
            renamed != nullptr && saved(session_->save_category(*renamed))) {
            refreshVault();
        }
    }
}

void VaultScreen::deleteCategory(qlonglong categoryId) {
    const core::Category* category = vault_ != nullptr ? findCategory(categoryId) : nullptr;
    if (category == nullptr) {
        return;
    }
    const QString name = QString::fromStdString(category->name);
    QStringList titles;  // the category's items, in the vault's order, for the warning
    for (const core::Entry& entry : vault_->entries) {
        if (entry.category_id == categoryId) {
            titles << QString::fromStdString(entry.title);
        }
    }
    DeleteCategoryDialog dialog(name, titles, window());
    if (dialog.exec() != QDialog::Accepted) {
        return;  // cancelled, before or during the countdown: nothing was deleted
    }
    forgetUndo();  // a credential waiting for Undo is deleted first, so the file and the screen agree
    const QString quotedName = Text::tr("\u201c") + name + Text::tr("\u201d");
    const QString itemsText = credentialsCount(static_cast<qsizetype>(titles.size()));
    const bool withItems = dialog.choice() == DeleteCategoryDialog::Choice::WithItems;
    if (!saved(session_->delete_category(categoryId, withItems ? core::CategoryCredentials::Delete
                                                               : core::CategoryCredentials::KeepUncategorized))) {
        return;
    }
    if (withItems) {
        core::delete_category_and_entries(vault_->categories, vault_->entries, categoryId);
        emit notify(QString(Text::tr("Deleted %1 and %2.")).arg(quotedName, itemsText));
    } else {
        core::delete_category(vault_->categories, vault_->entries, categoryId);
        emit notify(titles.isEmpty() ? QString(Text::tr("Deleted %1.")).arg(quotedName)
                                     : QString(Text::tr("Deleted %1. Its %2 are now Uncategorized.")).arg(quotedName, itemsText));
    }
    refreshVault();  // the sidebar falls back to All Items if this category was selected; a deleted
                     // item that was open leaves the detail panel
}

void VaultScreen::moveCategory(qlonglong categoryId, int position) {
    if (vault_ != nullptr && position >= 0
        && core::move_category(vault_->categories, categoryId, static_cast<std::size_t>(position))) {
        saveCategoryOrder();
        refreshVault();  // the sidebar rebuilds its rows in the new order, keeping the selection
    }
}

namespace {

// The filter fields the "Search in" chip offers, in the search's ranking order.
// (Made on first use, after the language is loaded.)
const std::vector<std::pair<core::SearchField, QString>>& searchInFields() {
    static const std::vector<std::pair<core::SearchField, QString>> fields = {
        {core::SearchField::Title, Text::tr("Title")},       {core::SearchField::Subtitle, Text::tr("Description")},
        {core::SearchField::Website, Text::tr("Website")},   {core::SearchField::Username, Text::tr("Username")},
        {core::SearchField::Tags, Text::tr("Tags")},         {core::SearchField::Category, Text::tr("Category")},
        {core::SearchField::Notes, Text::tr("Notes")},
    };
    return fields;
}

// The Updated chip's choices: what is written after updated:, and the words shown.
const std::vector<std::pair<const char*, QString>>& updatedChoices() {
    static const std::vector<std::pair<const char*, QString>> choices = {
        {"7d", Text::tr("Last 7 days")}, {"30d", Text::tr("Last 30 days")}, {">1y", Text::tr("Older than a year")}};
    return choices;
}

const char* updatedValue(core::UpdatedWithin when) {
    switch (when) {
    case core::UpdatedWithin::Last7Days: return "7d";
    case core::UpdatedWithin::Last30Days: return "30d";
    case core::UpdatedWithin::OlderThanYear: return ">1y";
    case core::UpdatedWithin::Any: break;
    }
    return "";
}

// Every value of a filter typed one or more times ("tag:a,b tag:c" -> a, b, c), folded.
std::vector<std::u32string> allValues(const std::vector<std::vector<std::u32string>>& groups) {
    std::vector<std::u32string> values;
    for (const auto& group : groups) {
        for (const std::u32string& value : group) {
            if (std::find(values.begin(), values.end(), value) == values.end()) {
                values.push_back(value);
            }
        }
    }
    return values;
}

bool listed(const std::vector<std::u32string>& values, const std::string& name) {
    return std::find(values.begin(), values.end(), core::fold(name)) != values.end();
}

// "Streaming", or "Streaming +2" for three values: what an active chip shows.
QString chipValue(const QStringList& values) {
    if (values.isEmpty()) {
        return {};
    }
    return values.size() == 1 ? values.first() : QString("%1 +%2").arg(values.first()).arg(values.size() - 1);
}

}  // namespace

void VaultScreen::openSearchOptions() {
    if (vault_ == nullptr) {
        return;
    }
    if (searchOptions_ == nullptr) {
        searchOptions_ = new SearchOptions(window());
        connect(searchOptions_, &SearchOptions::searchRequested, this, [this](const QString& text) {
            searchOptions_->dismiss();
            setSearchText(text);
            rememberSearch();
        });
    }
    if (filterDropdown_ != nullptr) {
        filterDropdown_->dismiss();
    }
    hideSearchHistory();
    QStringList categories;
    for (const core::Category& category : vault_->categories) {
        categories << QString::fromStdString(category.name);
    }
    QStringList tags;
    for (const std::string& tag : core::all_tags(vault_->entries)) {
        tags << QString::fromStdString(tag);
    }
    QWidget* toggle = nullptr;
    for (QObject* object : optionsAction_->associatedObjects()) {
        if (auto* button = qobject_cast<QWidget*>(object); button != nullptr && button != search_) {
            toggle = button;
        }
    }
    searchOptions_->open(search_, toggle, search_->text(), categories, tags);
}

void VaultScreen::setSearchText(const QString& text) {
    search_->setText(text);  // onSearchTextChanged: the list, the counts and the chips follow
}

void VaultScreen::syncFilterChips() {
    const core::SearchQuery query = core::parse_search(search_->text().toStdString());

    // Each value as the vault spells it ("Streaming"), or as typed when the vault has no such one.
    const auto spelled = [](const std::vector<std::u32string>& values, const std::vector<std::string>& known) {
        QStringList shown;
        for (const std::u32string& value : values) {
            const auto match = std::find_if(known.begin(), known.end(),
                                            [&value](const std::string& name) { return core::fold(name) == value; });
            shown << (match != known.end() ? QString::fromStdString(*match) : QString::fromStdU32String(value));
        }
        return shown;
    };
    std::vector<std::string> categoryNames;
    std::vector<std::string> tagNames;
    if (vault_ != nullptr) {
        for (const core::Category& category : vault_->categories) {
            categoryNames.push_back(category.name);
        }
        tagNames = core::all_tags(vault_->entries);
    }
    const QStringList categories = spelled(allValues(query.categories), categoryNames);
    const QStringList tags = spelled(allValues(query.tags), tagNames);
    QStringList missing;
    if (query.without_password) missing << "password";
    if (query.without_website) missing << "website";
    if (query.without_category) missing << "category";
    QString updated;
    for (const auto& [value, label] : updatedChoices()) {
        if (std::string(value) == updatedValue(query.updated)) {
            updated = label;
        }
    }
    QStringList fields;
    for (const auto& [field, name] : searchInFields()) {
        if (query.searches(field) && !query.fields.empty()) {
            fields << name;
        }
    }

    // Inside a sidebar category (or Favorites) that chip would only repeat it: hidden.
    const bool categoryChip = !sidebarFilter_.category_id && !sidebarFilter_.uncategorized_only;
    const bool favoritesChip = !sidebarFilter_.favorites_only;
    const bool anyFilter = !query.tags.empty() || !query.categories.empty() || !query.sites.empty() || !query.users.empty() ||
                           !query.fields.empty() || query.favorites_only || query.without_password ||
                           query.without_website || query.without_category ||
                           query.updated != core::UpdatedWithin::Any;

    // The chips cross-fade into their new look when something changed (not on every keystroke).
    const QString state = QStringList{categories.join(','), tags.join(','), missing.join(','), fields.join(','), updated,
                                      QString::number(query.favorites_only), QString::number(categoryChip),
                                      QString::number(favoritesChip), QString::number(anyFilter)}
                              .join('|');
    if (state == chipState_) {
        return;
    }
    if (!chipState_.isEmpty() && filterBar_->isVisible()) {
        crossFade(filterBar_);
    }
    chipState_ = state;

    filterBar_->chip(FilterBar::Category)->setVisible(categoryChip);
    filterBar_->chip(FilterBar::Category)->setState(!categories.isEmpty(), chipValue(categories));
    filterBar_->chip(FilterBar::Tags)->setState(!tags.isEmpty(), chipValue(tags));
    filterBar_->chip(FilterBar::Favorites)->setVisible(favoritesChip);
    filterBar_->chip(FilterBar::Favorites)->setState(query.favorites_only);
    filterBar_->chip(FilterBar::Missing)->setState(!missing.isEmpty(), chipValue(missing));
    filterBar_->chip(FilterBar::Updated)->setState(!updated.isEmpty(), updated);
    filterBar_->chip(FilterBar::SearchIn)->setState(!fields.isEmpty(), chipValue(fields));
    filterBar_->setClearAllVisible(anyFilter);
}

void VaultScreen::openFilterChip(FilterBar::Chip which) {
    if (vault_ == nullptr) {
        return;
    }
    const std::string text = search_->text().toStdString();
    const core::SearchQuery query = core::parse_search(text);
    if (which == FilterBar::Favorites) {  // a plain on/off chip: no dropdown
        setSearchText(QString::fromStdString(core::set_switch(text, "is:fav", !query.favorites_only)));
        return;
    }
    if (filterDropdown_ == nullptr) {
        filterDropdown_ = new FilterDropdown(window());
        connect(filterDropdown_, &FilterDropdown::changed, this,
                [this](const QStringList& values) { applyChipValues(openChip_, values); });
    }

    std::vector<FilterOption> options;
    QString heading;
    QString empty;
    bool searchable = false;
    switch (which) {
    case FilterBar::Category: {
        const core::VaultCounts counts = core::count_entries(vault_->entries);
        const std::vector<std::u32string> chosen = allValues(query.categories);
        for (const core::Category& category : vault_->categories) {
            options.push_back({QString::fromStdString(category.name), QString::fromStdString(category.name),
                               QString::fromStdString(category.icon),
                               static_cast<int>(counts.in_category(category.id)), listed(chosen, category.name)});
        }
        heading = Text::tr("Show credentials in any of these categories");
        empty = Text::tr("No categories yet");
        searchable = vault_->categories.size() > 6;
        break;
    }
    case FilterBar::Tags: {
        const std::vector<std::u32string> chosen = allValues(query.tags);
        // Every tag, most used first (equal counts A to Z).
        for (const core::TagCount& tag : core::overview(vault_->entries, 0, static_cast<std::size_t>(-1)).top_tags) {
            options.push_back({QString::fromStdString(tag.tag), QString::fromStdString(tag.tag), {},
                               static_cast<int>(tag.count), listed(chosen, tag.tag)});
        }
        heading = Text::tr("Show credentials with any of these tags");
        empty = Text::tr("No tags yet. Add tags to a credential in its editor.");
        searchable = true;
        break;
    }
    case FilterBar::Missing: {
        const core::VaultOverview overview = core::overview(vault_->entries, 0, 0);
        options.push_back({"password", Text::tr("No password"), "key-round", static_cast<int>(overview.without_password),
                           query.without_password});
        options.push_back({"website", Text::tr("No website"), "globe", static_cast<int>(overview.without_website),
                           query.without_website});
        options.push_back({"category", Text::tr("No category"), "inbox", static_cast<int>(overview.uncategorized),
                           query.without_category});
        heading = Text::tr("Show credentials that are missing");
        break;
    }
    case FilterBar::Updated: {
        // Each choice with how many items it covers right now.
        const std::int64_t now = QDateTime::currentSecsSinceEpoch();
        for (const auto& [value, label] : updatedChoices()) {
            core::SearchQuery when = core::parse_search(std::string("updated:") + value);
            when.now = now;
            const auto count = std::count_if(vault_->entries.begin(), vault_->entries.end(),
                                             [&when](const core::Entry& entry) {
                                                 return core::search_entry(entry, when, "").matched;
                                             });
            options.push_back({value, label, {}, static_cast<int>(count), std::string(value) == updatedValue(query.updated)});
        }
        heading = Text::tr("Show credentials last changed");
        openChip_ = which;
        filterDropdown_->open(filterBar_->chip(which), heading, std::move(options), false, {}, true);
        return;
    }
    case FilterBar::SearchIn:
        for (const auto& [field, name] : searchInFields()) {
            options.push_back({QString::fromStdString(core::field_name(field)), name, {}, -1,
                               !query.fields.empty() && query.searches(field)});
        }
        heading = Text::tr("Search only in (each one gets its own section)");
        break;
    default:
        return;
    }
    openChip_ = which;
    filterDropdown_->open(filterBar_->chip(which), heading, std::move(options), searchable, empty);
}

void VaultScreen::applyChipValues(FilterBar::Chip which, const QStringList& values) {
    std::vector<std::string> chosen;
    for (const QString& value : values) {
        chosen.push_back(value.toStdString());
    }
    std::string text = search_->text().toStdString();
    switch (which) {
    case FilterBar::Category:
        text = core::set_filter(text, "cat", chosen, true);
        break;
    case FilterBar::Tags:
        text = core::set_filter(text, "tag", chosen, true);
        break;
    case FilterBar::Missing:
        for (const char* what : {"password", "website", "category"}) {
            const bool on = std::find(chosen.begin(), chosen.end(), what) != chosen.end();
            text = core::set_switch(text, std::string("no:") + what, on);
        }
        break;
    case FilterBar::Updated:  // one choice at most
        text = core::set_filter(text, "updated", chosen, true);
        break;
    case FilterBar::SearchIn:
        text = core::set_filter(text, "in", chosen, false);
        break;
    default:
        return;
    }
    setSearchText(QString::fromStdString(text));
}

void VaultScreen::clearFilterChip(FilterBar::Chip which) {
    if (filterDropdown_ != nullptr && filterDropdown_->anchor() == filterBar_->chip(which)) {
        filterDropdown_->dismiss();
    }
    if (which == FilterBar::Favorites) {
        setSearchText(QString::fromStdString(core::set_switch(search_->text().toStdString(), "is:fav", false)));
    } else {
        applyChipValues(which, {});  // none chosen: its filters are removed from the text
    }
}

void VaultScreen::onSearchTextChanged(const QString& text) {
    sidebarFilter_.query = text.trimmed().toStdString();
    applyFilter(true);  // the results cross-fade as you type
    if (text.isEmpty() && search_->hasFocus()) {
        showSearchHistory();
    } else {
        hideSearchHistory();
    }
}

void VaultScreen::setMasterStrength(std::optional<core::Strength> strength) {
    masterStrength_ = strength;
    if (vault_ != nullptr) {
        updateHealth();
    }
}

void VaultScreen::applySettings(const core::Settings& settings) {
    autoLockMinutes_ = settings.auto_lock_minutes;
    // D1: once saved (just after this), the Activity tab shows whether previous passwords are kept.
    QTimer::singleShot(0, this, [this] {
        if (const core::Entry* shown = findEntry(detail_->shownId())) {
            showActivityTab(*shown, false);
        }
    });
    if (pages_ != nullptr && pages_->currentWidget() == security_) {
        QTimer::singleShot(0, this, [this] { showSecurityState(); });  // e.g. a new backup time
    }
    if (SiteIconService* icons = SiteIconService::instance(); icons != nullptr && icons->enabled() != settings.show_website_icons) {
        const bool unlocked = session_ != nullptr && session_->is_unlocked();
        icons->setEnabled(settings.show_website_icons);  // off: hidden, nothing downloaded; the saved ones are kept
        if (settings.show_website_icons && unlocked) {
            icons->load(session_->site_icons(), session_->site_banners());
        }
    }
    if (vault_ != nullptr) {
        updateHealth();
    }
    defaultCategory_ = settings.default_category;
    detail_->setRevealSeconds(settings.reveal_hide_seconds);
    rememberSearches_ = settings.remember_searches;
    if (!rememberSearches_) {
        recentSearches_.clear();  // turned off: forget the ones kept so far
        hideSearchHistory();
    }
    if (!applied_ || applied_->recent_generations != settings.recent_generations ||
        applied_->recent_minutes != settings.recent_minutes) {
        generator_->setHistoryOptions(settings.recent_generations, settings.recent_minutes);
    }
    // The generator only starts over when its own defaults changed, not for any other setting.
    if (!applied_ || applied_->generator_preset != settings.generator_preset ||
        applied_->password_length != settings.password_length ||
        applied_->passphrase_words != settings.passphrase_words) {
        const QString preset = QString::fromStdString(settings.generator_preset);
        generator_->setDefaults(preset, settings.password_length, settings.passphrase_words);
        editor_->setGeneratorDefaults(preset, settings.password_length, settings.passphrase_words);
    }
    settings_->setPresetNames(generator_->savedPresetNames());
    applied_ = settings;
    requestSiteIcons();  // switched on: ask now (does nothing while off)
}

void VaultScreen::rememberSearch() {
    if (!rememberSearches_) {
        return;  // off in Settings
    }
    const QString text = search_->text().trimmed();
    if (text.size() < 2) {
        return;
    }
    recentSearches_.removeIf([&text](const QString& old) { return old.compare(text, Qt::CaseInsensitive) == 0; });
    recentSearches_.prepend(text);
    while (recentSearches_.size() > kRecentSearches) {
        recentSearches_.removeLast();
    }
}

void VaultScreen::showSearchHistory() {
    if (recentSearches_.isEmpty() || vault_ == nullptr) {
        hideSearchHistory();
        return;
    }
    // Rebuilt each time it opens (never while one of its own buttons is being clicked).
    if (searchHistory_ == nullptr) {
        searchHistory_ = new QFrame(listCard_);
        searchHistory_->setObjectName("searchHistory");
    }
    for (QObject* child : searchHistory_->children()) {
        if (auto* widget = qobject_cast<QWidget*>(child)) {
            widget->hide();
            widget->deleteLater();
        }
    }
    delete searchHistory_->layout();
    auto* layout = new QVBoxLayout(searchHistory_);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->setSpacing(2);
    auto* title = new QLabel(Text::tr("Recent searches"), searchHistory_);
    title->setObjectName("historyTitle");
    auto* clearButton = new QPushButton(Text::tr("Clear"), searchHistory_);
    clearButton->setObjectName("historyClear");
    clearButton->setFocusPolicy(Qt::NoFocus);  // clicking keeps the typing in the search box
    clearButton->setCursor(Qt::PointingHandCursor);
    connect(clearButton, &QPushButton::clicked, this, [this] {
        recentSearches_.clear();
        hideSearchHistory();
    });
    auto* header = new QHBoxLayout;
    header->setContentsMargins(8, 2, 2, 2);
    header->addWidget(title);
    header->addStretch();
    header->addWidget(clearButton);
    layout->addLayout(header);
    for (const QString& text : recentSearches_) {
        auto* row = new QPushButton(icon("clock", QColor(palette::kTextMuted), 14), text, searchHistory_);
        row->setObjectName("historyRow");
        row->setFocusPolicy(Qt::NoFocus);
        row->setCursor(Qt::PointingHandCursor);
        connect(row, &QPushButton::clicked, this, [this, text] { search_->setText(text); });  // a copy of the text
        layout->addWidget(row);
    }
    const QPoint at = search_->mapTo(listCard_, QPoint(0, search_->height() + 6));
    searchHistory_->setGeometry(at.x(), at.y(), search_->width(), searchHistory_->sizeHint().height());
    searchHistory_->raise();
    searchHistory_->show();
}

void VaultScreen::hideSearchHistory() {
    if (searchHistory_ != nullptr) {
        searchHistory_->hide();
    }
}

void VaultScreen::onEntrySelectionChanged() {
    const std::vector<std::int64_t> ids = selectedIds();
    if (ids.size() >= 2) {  // several chosen: the selection panel (X1)
        if (editorOpen_ && !confirmLeaveEditor()) {
            const QSignalBlocker block(list_->selectionModel());
            selectEntry(editorAnchorId_);
            return;
        }
        if (editorOpen_) {
            closeEditor();
        }
        showSelection(ids);
        return;
    }
    if (detailStack_->currentWidget() == selectionPanel_) {
        crossFade(detailStack_);
        detailStack_->setCurrentWidget(detail_);
        selectionPanel_->clear();
    }
    const QModelIndexList chosen = list_->selectionModel()->selectedIndexes();
    const core::Entry* entry = chosen.isEmpty() ? nullptr : model_->entryAt(chosen.first().row());
    if (editorOpen_) {
        // The list changing under the editor (a filter, the same row chosen again) is fine.
        if (entry == nullptr || entry->id == editorAnchorId_) {
            return;
        }
        const std::int64_t wanted = entry->id;
        if (!confirmLeaveEditor()) {
            // Keep editing: the chosen row goes back to the one being edited.
            const QSignalBlocker block(list_->selectionModel());
            const int row = model_->rowOf(editorAnchorId_);
            if (row >= 0) {
                list_->selectionModel()->setCurrentIndex(model_->index(row), QItemSelectionModel::ClearAndSelect);
            } else {
                list_->selectionModel()->clearSelection();
            }
            list_->viewport()->update();
            return;
        }
        entry = findEntry(wanted);
        if (entry == nullptr) {
            return;
        }
    }
    if (entry == nullptr) {
        detail_->clear();
        return;
    }
    if (!sidebarFilter_.query.empty()) {
        rememberSearch();  // it found what you wanted
    }
    const bool chosenNow = detail_->shownId() != entry->id;  // not just refreshed
    detail_->showEntry(*entry, categoryName(entry->category_id), categoryIcon(entry->category_id));
    showSecurityTab(*entry, chosenNow);
    showActivityTab(*entry, chosenNow);
}

void VaultScreen::showSecurityTab(const core::Entry& entry, bool animate) {
    const core::CredentialSecurity security =
        core::credential_security(entry, report_, checks_, QDateTime::currentSecsSinceEpoch());
    std::vector<std::pair<std::int64_t, QString>> reused;
    for (const std::int64_t other : security.reused_with) {
        if (const core::Entry* found = findEntry(other)) {
            reused.emplace_back(other, QString::fromStdString(found->title));
        }
    }
    const bool checking = entry.has_password && checks_.count(entry.id) == 0 && unreadable_.count(entry.id) == 0;
    detail_->securityTab()->showSecurity(security, reused, checking, animate);
}

void VaultScreen::showActivityTab(const core::Entry& entry, bool animate) {
    if (session_ == nullptr || !session_->is_unlocked()) {
        return;
    }
    detail_->activityTab()->showActivity({entry.created_at, entry.updated_at, entry.last_used_at},
                                         session_->history_of(entry.id), session_->old_password_dates(entry.id),
                                         session_->settings().keep_password_history, animate);
}

void VaultScreen::revealOldPassword(std::int64_t id, std::size_t index, bool copy) {
    if (session_ == nullptr || id == 0) {
        return;
    }
    core::SecretBytes password;
    const core::session::Status status = session_->old_password_of(id, index, password);
    if (!status.ok()) {
        emit notify(Text::tr("Couldn't read that previous password."));
        return;
    }
    // Decrypted only now; the QString is the one copy that leaves here (shown or copied).
    const QString text = QString::fromUtf8(reinterpret_cast<const char*>(password.data()),
                                           static_cast<qsizetype>(password.size()));
    password.clear();
    if (copy) {
        emit copyRequested(text, true, Text::tr("Previous password"));
    } else {
        detail_->activityTab()->revealOldPassword(index, text);
    }
}

void VaultScreen::clearHistory(std::int64_t id) {
    if (session_ == nullptr || id == 0) {
        return;
    }
    const bool hasOld = !session_->old_password_dates(id).empty();
    ConfirmDialog dialog(Text::tr("Clear this history?"),
                         hasOld ? QString(Text::tr("This credential's history and its previous passwords are deleted. This "
                                          "can't be undone."))
                                : QString(Text::tr("This credential's history is deleted. This can't be undone.")),
                         Text::tr("Clear"), this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    if (!saved(session_->clear_history(id))) {
        return;
    }
    if (const core::Entry* entry = findEntry(id)) {
        showActivityTab(*entry, false);
    }
    emit notify(Text::tr("History cleared."));
}

core::EntryFilter VaultScreen::currentFilter() const {
    core::EntryFilter filter = sidebarFilter_;  // the search text holds every filter (the chips write it)
    filter.now = QDateTime::currentSecsSinceEpoch();  // for updated: and is:old
    filter.password_flags = passwordFlags_;           // for is:weak, is:fair and is:reused
    return filter;
}

void VaultScreen::applyFilter(bool fade) {
    if (fade) {
        crossFade(listStack_);  // the old rows fade into the new ones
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
    updateWelcome();  // the welcome panel's numbers follow every change
    const std::size_t total = vault_ != nullptr ? vault_->entries.size() : 0;
    const core::TabCounts counts =
        vault_ != nullptr ? core::count_tabs(vault_->entries, currentFilter(), vault_->categories) : core::TabCounts{};
    listTabParts_[0].badge->setText(QString::number(counts.all));
    listTabParts_[1].badge->setText(QString::number(counts.favorites));
    listTabParts_[2].badge->setText(QString::number(counts.recent));  // hidden: Recent shows no count
    for (const ListTabParts& parts : listTabParts_) {
        parts.badge->setMinimumWidth(parts.badge->fontMetrics().horizontalAdvance(parts.badge->text()) + 16);
    }
    fitListTabs();

    syncFilterChips();
    const core::SearchQuery query = core::parse_search(sidebarFilter_.query);
    const bool searching = !query.words.empty() || !query.excluded.empty();
    const bool filtering = !query.empty() && !searching;

    const int shown = model_->rowCount();
    footer_->setText(QString(Text::tr("Showing %1 of %2")).arg(shown).arg(credentialsCount(total)));

    if (shown == 0) {
        QString message = Text::tr("No credentials in this category yet.");
        if (searching) {
            message = Text::tr("No credentials match your search.");
        } else if (filtering) {
            message = Text::tr("No credentials match the filters.");
        } else if (tab_ == core::ListTab::Recent) {
            message = Text::tr("Nothing used yet.\nItems you copy, reveal or open show up here.");
        } else if (tab_ == core::ListTab::Favorites || sidebarFilter_.favorites_only) {
            message = Text::tr("No favorites yet.\nClick the star on a credential to add it.");
        }
        emptyLabel_->setText(message);
        listStack_->setCurrentWidget(emptyLabel_);
    } else {
        listStack_->setCurrentWidget(listHolder_);
    }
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
    if (vault_ == nullptr || !core::toggle_favorite(vault_->entries, entryId) || !saveCredential(entryId, std::nullopt)) {
        return;
    }
    sidebar_->setData(vault_->categories, core::count_entries(vault_->entries));  // Favorites count
    settings_->setCategories(vault_->categories);
    reloadEntries();
}

void VaultScreen::showRowMenu(qlonglong entryId, const QPoint& globalPos) {
    const core::Entry* entry = findEntry(entryId);
    if (entry == nullptr) {
        return;
    }
    QMenu menu(this);
    QAction* copyUser = menu.addAction(icon("user", QColor(palette::kTextSecondary), 16), Text::tr("Copy username"));
    QAction* copyPass = menu.addAction(icon("lock", QColor(palette::kTextSecondary), 16), Text::tr("Copy password"));
    QAction* open = menu.addAction(icon("external-link", QColor(palette::kTextSecondary), 16), Text::tr("Open website"));
    copyUser->setEnabled(!entry->username.empty());
    copyPass->setEnabled(entry->has_password);
    open->setEnabled(core::is_openable_web_url(entry->url));
    menu.addSeparator();
    QAction* editAction = menu.addAction(icon("pencil", QColor(palette::kTextSecondary), 16), Text::tr("Edit"));
    editAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_E));  // shown as a hint
    menu.addSeparator();
    const int row = model_->rowOf(entryId);
    const int rows = model_->rowCount();
    QAction* up = menu.addAction(icon("arrow-up", QColor(palette::kTextSecondary), 16), Text::tr("Move up"));
    QAction* down = menu.addAction(icon("arrow-down", QColor(palette::kTextSecondary), 16), Text::tr("Move down"));
    QAction* top = menu.addAction(icon("arrow-up-to-line", QColor(palette::kTextSecondary), 16), Text::tr("Move to top"));
    QAction* bottom = menu.addAction(icon("arrow-down-to-line", QColor(palette::kTextSecondary), 16), Text::tr("Move to bottom"));
    up->setShortcut(QKeySequence(Qt::ALT | Qt::Key_Up));  // shown as a hint; the list handles the keys
    down->setShortcut(QKeySequence(Qt::ALT | Qt::Key_Down));
    QString why;
    const bool movable = canRearrange(&why);
    up->setEnabled(movable && row > 0);
    top->setEnabled(movable && row > 0);
    down->setEnabled(movable && row >= 0 && row < rows - 1);
    bottom->setEnabled(movable && row >= 0 && row < rows - 1);
    if (!movable) {
        menu.setToolTipsVisible(true);
        for (QAction* move : {up, down, top, bottom}) {
            move->setToolTip(why);
        }
    }
    menu.addSeparator();
    QAction* deleteAction = menu.addAction(icon("trash", QColor(palette::kDanger), 16), Text::tr("Delete\u2026"));
    deleteAction->setShortcut(QKeySequence(Qt::Key_Delete));  // shown as a hint; the list handles the key
    QAction* chosen = menu.exec(globalPos);  // waits until the menu closes
    if (chosen == up) {
        moveToGap(entryId, row - 1);
    } else if (chosen == down) {
        moveToGap(entryId, row + 2);
    } else if (chosen == top) {
        moveToGap(entryId, 0);
    } else if (chosen == bottom) {
        moveToGap(entryId, rows);
    }
    if (chosen == copyUser) {
        copyField(entryId, "username");
    } else if (chosen == copyPass) {
        copyField(entryId, "password");
    } else if (chosen == open) {
        openWebsite(entryId);
    } else if (chosen == editAction) {
        editEntry(entryId);
    } else if (chosen == deleteAction) {
        deleteEntry(entryId);
    }
}

void VaultScreen::copyField(std::int64_t id, const char* field) {
    const core::Entry* entry = findEntry(id);
    if (entry == nullptr) {
        return;
    }
    const std::string which = field;
    if (which == "password") {
        std::optional<std::string> password = passwordOf(id);  // decrypted only now, for this copy
        if (!password) {
            return;
        }
        emit copyRequested(QString::fromStdString(*password), true, Text::tr("Password"));
        core::wipe_secret(*password);
        markUsed(id, core::history::EventKind::CopiedPassword);
    } else if (which == "username") {
        emit copyRequested(QString::fromStdString(entry->username), false, Text::tr("Username"));
        markUsed(id, core::history::EventKind::CopiedUsername);
    } else {
        emit copyRequested(QString::fromStdString(entry->url), false, Text::tr("Website"));
        markUsed(id, std::nullopt);
    }
}

void VaultScreen::revealPassword(std::int64_t id) {
    const core::Entry* entry = findEntry(id);
    if (entry == nullptr || id != detail_->shownId()) {
        return;
    }
    std::optional<std::string> password = passwordOf(id);  // decrypted only now, to show it
    if (!password) {
        return;
    }
    detail_->revealPassword(QString::fromStdString(*password));
    core::wipe_secret(*password);
    markUsed(id, core::history::EventKind::Revealed);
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
    markUsed(id, core::history::EventKind::OpenedWebsite);
}

void VaultScreen::markUsed(std::int64_t id, std::optional<core::history::EventKind> use) {
    if (vault_ == nullptr || session_ == nullptr) {
        return;
    }
    const std::int64_t now = QDateTime::currentSecsSinceEpoch();
    if (use) {
        // D1: the last-used time and the activity event, saved together.
        if (findEntry(id) == nullptr || !saved(session_->record_use(id, *use, now))) {
            return;
        }
        core::mark_used(vault_->entries, id, now);  // the screens' copy too
        reloadEntries();  // Recent tab order and count, "Last used" and the Activity tab
    } else if (core::mark_used(vault_->entries, id, now) && saveCredential(id, std::nullopt)) {
        reloadEntries();
    }
}

void VaultScreen::refreshVault() {
    if (vault_ == nullptr) {
        return;
    }
    sidebar_->setData(vault_->categories, core::count_entries(vault_->entries));
    settings_->setCategories(vault_->categories);
    model_->setCategories(vault_->categories);
    model_->setEntries(vault_->entries);  // the list keeps its own copy
    if (editorOpen_) {
        editor_->setCategories(vault_->categories);  // a category made or changed while editing is there at once
    }
    applySelection(sidebar_->selection());  // re-filters (and falls back to All Items if needed)
    updateHealth();
    requestSiteIcons();  // a new or changed website: its icon (only sites not asked yet)
}

void VaultScreen::requestSiteIcons() {
    SiteIconService* icons = SiteIconService::instance();
    if (icons == nullptr || !icons->enabled() || vault_ == nullptr || session_ == nullptr || !session_->is_unlocked()) {
        return;
    }
    std::vector<std::string> websites;
    websites.reserve(vault_->entries.size());
    for (const core::Entry& entry : vault_->entries) {
        if (!entry.url.empty()) {
            websites.push_back(entry.url);
        }
    }
    icons->request(websites, session_->site_icons(), session_->site_banners());
}

bool VaultScreen::handleListKey(QKeyEvent* event) {
    const int rows = model_->rowCount();
    if (dragging_ && event->key() == Qt::Key_Escape) {
        finishDrag(false);  // cancel: the row slides back
        return true;
    }
    if (event->modifiers() == Qt::AltModifier && (event->key() == Qt::Key_Up || event->key() == Qt::Key_Down)) {
        // Alt+Up / Alt+Down: move the item under the cursor one place.
        const QModelIndex current = list_->currentIndex();
        QString why;
        if (!current.isValid()) {
            return true;
        }
        if (!canRearrange(&why)) {
            QToolTip::showText(list_->viewport()->mapToGlobal(list_->visualRect(current).center()), why, list_);
            return true;
        }
        const int row = current.row();
        const int gap = event->key() == Qt::Key_Up ? row - 1 : row + 2;
        if (gap >= 0 && gap <= rows) {
            moveToGap(model_->index(row).data(EntryListModel::IdRole).toLongLong(), gap);
        }
        return true;
    }
    if (event->key() == Qt::Key_Escape && selectedIds().size() >= 2) {
        list_->selectionModel()->clearSelection();  // Esc lets go of a multi-selection
        return true;
    }
    if (event->key() == Qt::Key_Delete && selectedIds().size() >= 2) {
        deleteSelected();
        return true;
    }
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
    case Qt::Key_Delete: {
        const std::int64_t chosen = detail_->shownId();
        const std::int64_t id = chosen != 0 ? chosen
                                            : (current.isValid() ? current.data(EntryListModel::IdRole).toLongLong() : 0);
        if (id != 0) {
            deleteEntry(id);
        }
        return true;
    }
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
    // Headings of a grouped search can't hold the cursor: step on past them (back if at the end).
    const int step = (event->key() == Qt::Key_Up || event->key() == Qt::Key_PageUp || event->key() == Qt::Key_End) ? -1 : 1;
    while (row >= 0 && row < rows && model_->entryAt(row) == nullptr) {
        row += step;
    }
    if (row < 0 || row >= rows) {
        row = std::clamp(row, 0, rows - 1);
        while (row >= 0 && row < rows && model_->entryAt(row) == nullptr) {
            row -= step;
        }
        if (row < 0 || row >= rows) {
            return true;  // only headings
        }
    }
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
    }
    fitListTabs();  // the chosen tab may have changed which tabs show their names
}

void VaultScreen::moveTabHighlight(bool animate) {
    QAbstractButton* tab = listTabs_->checkedButton();
    if (tab == nullptr || tabHighlight_ == nullptr) {
        return;
    }
    const QRect target = tab->geometry();
    if (!animate && tabSlide_->state() == QAbstractAnimation::Running) {
        tabSlide_->setEndValue(target);  // the tabs were re-fitted mid-slide: aim at the new place
        return;
    }
    if (animate && motion::enabled() && isVisible() && tabHighlight_->isVisible() && !tabHighlight_->geometry().isEmpty()) {
        tabSlide_->stop();
        tabSlide_->setStartValue(tabHighlight_->geometry());
        tabSlide_->setEndValue(target);
        tabSlide_->start();
    } else {
        tabSlide_->stop();
        tabHighlight_->setGeometry(target);
    }
    tabHighlight_->show();
    tabHighlight_->lower();
}

void VaultScreen::fitListTabs() {
    if (listTabBar_ == nullptr || listTabParts_.empty()) {
        return;
    }
    const int spacing = tabRowLayout_->spacing();
    // Room for the tabs: the row minus the sort and + buttons while they sit in it.
    const int tools = sortButton_->width() + newButton_->width() + spacing * 2;
    const auto availableFor = [&](bool toolsHere) { return listTabBar_->width() - spacing * 2 - (toolsHere ? tools : 0); };
    // Smallest the tabs can get (step 3: the tabs not chosen show only their icon).
    const auto widthAt = [this](int level) {
        int total = 0;
        for (std::size_t i = 0; i < listTabParts_.size(); ++i) {
            const ListTabParts& parts = listTabParts_[i];
            const bool iconOnly = level >= 3 && !parts.button->isChecked();
            parts.icon->setVisible(level < 1 || iconOnly);
            parts.badge->setVisible(i != 2 && level < 2);
            parts.text->setVisible(!iconOnly);
            parts.button->layout()->invalidate();
            total += parts.button->layout()->sizeHint().width();
        }
        return total;
    };
    // Narrow card: sort and + move down beside the search box rather than squeeze the tabs
    // into each other; they come back once the tabs fit beside them again.
    const bool moveDown = widthAt(3) > availableFor(true);
    if (moveDown != toolsInSearchRow_) {
        toolsInSearchRow_ = moveDown;
        QHBoxLayout* from = moveDown ? tabRowLayout_ : searchRowLayout_;
        QHBoxLayout* to = moveDown ? searchRowLayout_ : tabRowLayout_;
        from->removeWidget(sortButton_);
        from->removeWidget(newButton_);
        to->addWidget(sortButton_);
        to->addWidget(newButton_);
    }
    const int available = availableFor(!toolsInSearchRow_);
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
                                     : i == 2 ? QString(Text::tr("Credentials you copied, revealed or opened, most recent first"))
                                              : QString());
            parts.button->layout()->invalidate();
            const int width = parts.button->layout()->sizeHint().width();
            parts.button->setFixedWidth(width);
            total += width;
        }
        if (total <= available) {
            break;
        }
    }
    listTabBar_->layout()->activate();  // tabs at their new sizes before the pill follows
    moveTabHighlight(false);
}

void VaultScreen::placeSearchExtras() {
    const int h = search_->height();
    searchIcon_->setGeometry(14, (h - 20) / 2, 20, 20);
}

void VaultScreen::focusList() {
    list_->setFocus(Qt::OtherFocusReason);
}

void VaultScreen::fitListToWholeRows() {
    // The list fills all the room down to "Showing N of M". (Snapping it to whole rows left up
    // to a row's height empty above the footer.) A row cut off at the bottom keeps rounded
    // corners: the rows are drawn inside a rounded frame (entry_row_delegate.cpp).
    list_->setFixedHeight(std::max(1, listHolder_->height()));
}

bool VaultScreen::canRearrange(QString* why) const {
    if (selectedIds().size() >= 2) {
        if (why != nullptr) {
            *why = Text::tr("Rearranging moves one credential at a time. Press Esc to clear the selection first.");
        }
        return false;
    }
    if (model_->grouped()) {
        if (why != nullptr) {
            *why = Text::tr("Search results split by field can't be rearranged. Choose \"All fields\" or clear the search.");
        }
        return false;
    }
    if (vault_ == nullptr || tab_ == core::ListTab::Recent) {
        if (why != nullptr) {
            *why = Text::tr("Recent is always newest first, so it can't be rearranged.");
        }
        return false;
    }
    return model_->rowCount() > 1;
}

void VaultScreen::setSortOrder(core::SortOrder order) {
    sort_ = order;
    const int index = static_cast<int>(order);
    if (index >= 0 && index < sortActions_.size()) {
        sortActions_[index]->setChecked(true);
        sortButton_->setToolTip(Text::tr("Sort: ") + sortActions_[index]->text());
    }
}

bool VaultScreen::moveToGap(qlonglong id, int gap, std::optional<QPoint> from) {
    const int fromRow = model_->rowOf(id);
    const int rows = model_->rowCount();
    if (vault_ == nullptr || fromRow < 0 || gap < 0 || gap > rows || gap == fromRow || gap == fromRow + 1
        || !canRearrange()) {
        return false;
    }
    // The neighbour it lands next to, in the list as shown.
    const bool after = gap > fromRow;
    const core::Entry* neighbour = model_->entryAt(after ? gap - 1 : gap);
    if (neighbour == nullptr) {
        return false;
    }
    const std::int64_t neighbourId = neighbour->id;

    // Where every row is now (in list coordinates, so scrolling can't confuse them), and a
    // picture of the moved row, before anything changes.
    QScrollBar* bar = list_->verticalScrollBar();
    QHash<qlonglong, int> oldY;
    for (int row = 0; row < rows; ++row) {
        oldY.insert(model_->index(row).data(EntryListModel::IdRole).toLongLong(),
                    list_->visualRect(model_->index(row)).top() + bar->value());
    }
    QStyleOptionViewItem option;
    option.initFrom(list_);
    option.rect = list_->visualRect(model_->index(fromRow));
    if (list_->selectionModel()->isSelected(model_->index(fromRow))) {
        option.state |= QStyle::State_Selected;
    }
    rowDelegate_->setDraggedRow(0);
    const QPixmap picture = rowDelegate_->rowPicture(option, model_->index(fromRow));

    // Another sort: what you see becomes "My order" first, so nothing jumps.
    if (sort_ != core::SortOrder::Custom) {
        core::adopt_order(vault_->entries, sort_);
        setSortOrder(core::SortOrder::Custom);
        model_->setView(currentFilter(), tab_, sort_);
    }
    if (!core::move_entry(vault_->entries, id, neighbourId, after)) {
        return false;
    }
    saveCredentialOrder();
    reloadEntries();
    const QModelIndex moved = model_->index(model_->rowOf(id));
    list_->scrollTo(moved);
    list_->selectionModel()->setCurrentIndex(moved, QItemSelectionModel::NoUpdate);  // the cursor stays on it

    // Slide: every row starts where it was and glides to its new place; the moved row's
    // picture travels on top.
    QHash<qlonglong, qreal> offsets;
    for (int row = 0; row < model_->rowCount(); ++row) {
        const qlonglong rowId = model_->index(row).data(EntryListModel::IdRole).toLongLong();
        if (rowId == id || !oldY.contains(rowId)) {
            continue;
        }
        const int was = oldY.value(rowId) - bar->value();
        const int now = list_->visualRect(model_->index(row)).top();
        if (was != now) {
            offsets.insert(rowId, was - now);
        }
    }
    const QPoint start = from ? *from : QPoint(option.rect.left(), oldY.value(id) - bar->value());
    rowDelegate_->startSlide(offsets, id, picture, start, list_->visualRect(moved).topLeft());
    return true;
}

void VaultScreen::startDrag() {
    const int row = model_->rowOf(pressId_);
    if (row < 0) {
        return;
    }
    dragging_ = true;
    const QModelIndex index = model_->index(row);
    const QRect rect = list_->visualRect(index);
    QStyleOptionViewItem option;
    option.initFrom(list_);
    option.rect = rect;
    option.state |= QStyle::State_Selected;  // the picked-up row is the chosen one
    dragGhost_ = new QLabel(list_->viewport());
    dragGhost_->setAttribute(Qt::WA_TransparentForMouseEvents);
    dragGhost_->setPixmap(rowDelegate_->rowPicture(option, index));  // solid: rows mustn't show through
    dragGhost_->setGeometry(rect);
    dragGhost_->show();
    dragGhost_->raise();
    dragGrabY_ = pressPos_.y() - rect.top();
    rowDelegate_->setDraggedRow(pressId_);
    list_->viewport()->setCursor(Qt::ClosedHandCursor);
    dragScroll_->start();
}

void VaultScreen::updateDrag(const QPoint& pos) {
    if (!dragging_ || dragGhost_ == nullptr) {
        return;
    }
    lastDragPos_ = pos;
    QWidget* viewport = list_->viewport();
    const int height = viewport->height();
    const int rowHeight = dragGhost_->height();

    // Near (or past) the top or bottom edge: scroll, faster the further out the mouse is.
    constexpr int kEdge = 40;
    int speed = 0;
    if (pos.y() < kEdge) {
        speed = -std::min(24, 2 + (kEdge - pos.y()) / 3);
    } else if (pos.y() > height - kEdge) {
        speed = std::min(24, 2 + (pos.y() - (height - kEdge)) / 3);
    }
    if (speed != 0) {
        list_->verticalScrollBar()->setValue(list_->verticalScrollBar()->value() + speed);
    }

    // The picture follows the mouse up and down (it stays in its column).
    const int y = std::clamp(pos.y() - dragGrabY_, -rowHeight / 2, height - rowHeight / 2);
    dragGhost_->move(dragGhost_->x(), y);

    // The gap it would drop into: above or below the row under its middle.
    const int middle = std::clamp(y + rowHeight / 2, 0, height - 1);
    const QModelIndex under = list_->indexAt(QPoint(viewport->width() / 2, middle));
    const int rows = model_->rowCount();
    int gap = rows;
    if (under.isValid()) {
        gap = under.row() + (middle > list_->visualRect(under).center().y() ? 1 : 0);
    }
    const int fromRow = model_->rowOf(pressId_);
    dropGap_ = gap;
    // No line where dropping would change nothing (just above or below itself).
    rowDelegate_->setDropGap(gap == fromRow || gap == fromRow + 1 ? -1 : gap);
    viewport->update();
}

void VaultScreen::finishDrag(bool drop) {
    dragScroll_->stop();
    const qlonglong id = pressId_;
    const QPoint ghostAt = dragGhost_ != nullptr ? dragGhost_->pos() : QPoint();
    const QPixmap picture = dragGhost_ != nullptr ? dragGhost_->pixmap() : QPixmap();
    delete dragGhost_;
    dragGhost_ = nullptr;
    dragging_ = false;
    pressId_ = 0;
    rowDelegate_->setDropGap(-1);
    list_->viewport()->unsetCursor();
    const bool moved = drop && moveToGap(id, dropGap_, ghostAt);
    rowDelegate_->setDraggedRow(0);
    if (!moved) {
        // Cancelled (or dropped where it was): the picture slides back to its row.
        const int row = model_->rowOf(id);
        if (row >= 0 && !picture.isNull()) {
            rowDelegate_->startSlide({}, id, picture, ghostAt, list_->visualRect(model_->index(row)).topLeft());
        }
    }
    dropGap_ = -1;
    list_->viewport()->update();
}

// --- Adding and editing items (M8) ---

namespace {

QString quoted(const std::string& text) {
    return QString("\"%1\"").arg(QString::fromStdString(text));
}

}  // namespace

void VaultScreen::showPage(Page page) {
    QWidget* target = page == Page::Generator  ? static_cast<QWidget*>(generator_)
                      : page == Page::Settings ? static_cast<QWidget*>(settings_)
                      : page == Page::Security ? static_cast<QWidget*>(security_)
                                               : vaultPage_;
    if (pages_->currentWidget() == target) {
        return;
    }
    if (page != Page::Generator && generator_->picking()) {
        generator_->stopPicking();  // left by the sidebar: the editor is still there, as it was
    }
    if (page == Page::Generator && !generator_->picking() && !confirmLeaveEditor()) {
        // Stayed: the sidebar goes back to the page still showing.
        sidebar_->select(pages_->currentWidget() == settings_   ? SidebarSelection{SidebarSelection::Kind::Settings, 0}
                         : pages_->currentWidget() == security_ ? SidebarSelection{SidebarSelection::Kind::Security, 0}
                                                                : SidebarSelection{});
        return;
    }
    if (page == Page::Settings && vault_ != nullptr) {
        settings_->setCategories(vault_->categories);
        settings_->setPresetNames(generator_->savedPresetNames());  // presets saved since
    }
    pages_->setCurrentWidget(target);
    switch (page) {
    case Page::Generator:
        pageTitle_->setText(Text::tr("Password Generator"));
        pageSubtitle_->setText(Text::tr("Create strong, secure passwords for your accounts."));
        break;
    case Page::Security:
        pageTitle_->setText(Text::tr("Security Center"));
        pageSubtitle_->setText(Text::tr("Monitor your vault's security, find risks, and keep your data protected."));
        break;
    case Page::Settings:
        pageTitle_->setText(Text::tr("Settings"));
        pageSubtitle_->setText(Text::tr("Customize VAULT to fit your workflow and security needs."));
        break;
    case Page::Vault:
        pageTitle_->setText(Text::tr("My Vault"));
        pageSubtitle_->setText(Text::tr("Welcome back."));
        break;
    }
    crossFade(pages_);
    emit bannerAreaChanged();
}

void VaultScreen::openGeneratorForEditor() {
    if (!editorOpen_) {
        return;
    }
    pickReturnTo_ = sidebar_->selection();
    generator_->startPicking(editor_->currentTitle());
    sidebar_->select(SidebarSelection{SidebarSelection::Kind::Generator, 0});  // the editor stays open
}

void VaultScreen::returnToEditor(const QString& password) {
    generator_->stopPicking();
    sidebar_->select(pickReturnTo_);  // back to the vault, where the editor still is
    if (!editorOpen_) {
        return;
    }
    if (!password.isEmpty()) {
        editor_->setGeneratedPassword(password);
        handOver_ = true;  // Recent Generations hears whether it gets saved
    }
}

void VaultScreen::startNewItemWith(const QString& password) {
    sidebar_->selectAllItems();  // back to the vault (signals applySelection)
    showGenerator(false);
    if (vault_ == nullptr || !confirmLeaveEditor()) {
        generator_->noteHandOver(Text::tr("Not saved"));
        return;
    }
    core::EntryDraft draft;
    draft.password = password.toStdString();
    draft.category_id = defaultCategoryIfAny();
    editingId_ = 0;
    editorAnchorId_ = detail_->shownId();
    editor_->start(EntryEditor::Mode::New, Text::tr("New credential"), draft, vault_->categories, core::tags_in_use(vault_->entries),
                   core::usernames_in_use(vault_->entries));
    core::wipe_secret(draft.password);
    openEditor();
    handOver_ = true;  // Recent Generations hears whether it gets saved
    editor_->focusTitle();
}

void VaultScreen::updateItemWith(const QString& password) {
    if (vault_ == nullptr || vault_->entries.empty()) {
        generator_->noteHandOver(Text::tr("Not saved"));
        return;
    }
    // The picker's rows: the best matches for what is typed, or the first items in list order.
    auto source = [this](const QString& typed) {
        std::vector<PickerItem> items;
        if (vault_ == nullptr) {
            return items;
        }
        constexpr std::size_t kMaxItems = 6;
        const core::SearchQuery query = core::parse_search(typed.trimmed().toStdString());
        auto add = [&items](const core::Entry& entry, const QString& note) {
            PickerItem item;
            item.line.kind = PaletteEntry::Kind::Item;
            item.line.title = QString::fromStdString(entry.title);
            item.line.detail = EntryListModel::secondLineOf(entry);
            item.line.website = QString::fromStdString(entry.url);
            item.line.note = note;
            item.id = entry.id;
            items.push_back(std::move(item));
        };
        if (query.empty()) {
            for (std::size_t i = 0; i < vault_->entries.size() && i < kMaxItems; ++i) {
                add(vault_->entries[i], {});
            }
        } else {
            const auto ranked = core::search_entries(vault_->entries, vault_->categories, query);
            for (std::size_t i = 0; i < ranked.size() && i < kMaxItems; ++i) {
                const core::Entry& entry = vault_->entries[ranked[i].index];
                add(entry, EntryListModel::foundInOf(entry, ranked[i].result));
                for (const auto& range : core::highlight(entry.title, query)) {
                    const int first = static_cast<int>(
                        QString::fromUtf8(entry.title.data(), static_cast<qsizetype>(range.first)).size());
                    const int last = static_cast<int>(
                        QString::fromUtf8(entry.title.data(), static_cast<qsizetype>(range.second)).size());
                    items.back().line.marks.append(QPoint(first, last - first));
                }
            }
        }
        return items;
    };
    ItemPicker picker(Text::tr("Update an existing credential"),
                      Text::tr("Choose the credential that gets this password. It opens in the editor: nothing changes "
                      "until you press Save."),
                      source, this);
    if (picker.exec() != QDialog::Accepted || !picker.chosenId() || findEntry(*picker.chosenId()) == nullptr) {
        generator_->noteHandOver(Text::tr("Not saved"));
        return;
    }
    const std::int64_t id = *picker.chosenId();
    sidebar_->selectAllItems();  // back to the vault (signals applySelection)
    showGenerator(false);
    if (pages_->currentWidget() == generator_) {
        generator_->noteHandOver(Text::tr("Not saved"));
        return;  // stayed (unsaved changes kept)
    }
    editEntry(id, false);
    if (editorOpen_ && editingId_ == id) {
        editor_->setGeneratedPassword(password);
        generator_->noteHandOver(QString(Text::tr("In %1, not saved yet")).arg(quoted(findEntry(id)->title)));
        handOver_ = true;
    } else {
        generator_->noteHandOver(Text::tr("Not saved"));
    }
}

std::optional<std::int64_t> VaultScreen::defaultCategoryIfAny() const {
    if (!defaultCategory_ || vault_ == nullptr) {
        return std::nullopt;
    }
    for (const core::Category& category : vault_->categories) {
        if (category.id == *defaultCategory_) {
            return defaultCategory_;
        }
    }
    return std::nullopt;  // it was deleted: new credentials start uncategorized
}

void VaultScreen::startNewItem() {
    if (vault_ == nullptr || !confirmLeaveEditor()) {
        return;
    }
    core::EntryDraft draft;
    draft.category_id = sidebarFilter_.category_id;  // adding while a category is chosen: it goes there
    if (!draft.category_id) {
        draft.category_id = defaultCategoryIfAny();  // otherwise the default from Settings
    }
    editingId_ = 0;
    editorAnchorId_ = detail_->shownId();
    editor_->start(EntryEditor::Mode::New, Text::tr("New credential"), draft, vault_->categories, core::tags_in_use(vault_->entries),
                   core::usernames_in_use(vault_->entries));
    openEditor();
    editor_->focusTitle();
}

void VaultScreen::editEntry(std::int64_t id, bool atTags) {
    if (vault_ == nullptr || findEntry(id) == nullptr) {
        return;
    }
    if (editorOpen_ && editingId_ == id) {  // already editing it
        if (atTags) {
            editor_->focusTags();
        }
        return;
    }
    if (!confirmLeaveEditor()) {
        return;
    }
    selectEntry(id);  // its row is the chosen one while it's edited
    const core::Entry* entry = findEntry(id);
    editingId_ = id;
    editorAnchorId_ = id;
    core::EntryDraft draft = core::draft_from(*entry);
    if (entry->has_password) {
        std::optional<std::string> password = passwordOf(id);  // decrypted for the form only
        if (!password) {
            return;
        }
        draft.password = std::move(*password);
    }
    editor_->start(EntryEditor::Mode::Edit, QString(Text::tr("Edit %1")).arg(quoted(entry->title)), draft,
                   vault_->categories, core::tags_in_use(vault_->entries),
                   core::usernames_in_use(vault_->entries));
    core::wipe_secret(draft.password);  // the form has its own copy now
    openEditor();
    if (atTags) {
        editor_->focusTags();
    } else {
        editor_->focusTitle();
    }
}

void VaultScreen::saveEditor() {
    if (vault_ == nullptr || !editorOpen_) {
        return;
    }
    if (!editor_->commitPendingTag()) {
        return;  // a typed tag that can't be added: its message is showing
    }
    core::EntryDraft draft = editor_->draft();
    struct WipeDraft {  // whatever happens below, the typed password goes when this function ends
        core::EntryDraft& d;
        ~WipeDraft() { core::wipe_secret(d.password); }
    } wipeDraft{draft};
    const core::EntryProblem problem = core::validate_entry(draft);
    if (problem != core::EntryProblem::None) {
        editor_->showProblem(problem);  // the field concerned shakes
        return;
    }
    const std::int64_t now = QDateTime::currentSecsSinceEpoch();
    const bool changed = editor_->isDirty();
    if (handOver_) {  // the generator's password is in this credential now
        generator_->noteHandOver(QString(Text::tr("Saved to %1")).arg(quoted(std::as_const(draft.title))));
        handOver_ = false;
    }
    if (editingId_ == 0) {
        forgetUndo();  // a pending delete goes first, so its id can't be given to the new credential
        const std::int64_t id = core::add_entry(vault_->entries, draft, now);
        if (!saveCredential(id, draft.password.empty() ? std::nullopt : std::optional<std::string_view>(draft.password))) {
            return;  // the form stays open with what was typed
        }
        closeEditor();
        showSavedEntry(id, true);
        emit notify(QString(Text::tr("Added %1")).arg(quoted(findEntry(id)->title)));
        return;
    }
    const std::int64_t id = editingId_;
    const bool updated = core::update_entry(vault_->entries, id, draft, now);
    if (updated && !saveCredential(id, draft.password_edited ? std::optional<std::string_view>(draft.password)
                                                             : std::nullopt)) {
        return;  // the form stays open with what was typed
    }
    closeEditor();
    if (updated) {
        showSavedEntry(id, false);
        if (changed) {
            emit notify(QString(Text::tr("Saved changes to %1")).arg(quoted(findEntry(id)->title)));
        }
    }
}

void VaultScreen::cancelEditor(bool byEscape) {
    // Cancel is a deliberate click: it leaves at once. Esc is easy to press by mistake, so with
    // changes it asks first.
    if (byEscape && !confirmLeaveEditor()) {
        return;
    }
    if (editorOpen_) {
        closeEditor();
    }
}

bool VaultScreen::confirmLeaveEditor() {
    if (!editorOpen_) {
        return true;
    }
    if (editor_->isDirty()) {
        const core::Entry* entry = editingId_ != 0 ? findEntry(editingId_) : nullptr;
        const QString message = entry != nullptr
            ? QString(Text::tr("Discard your changes to %1? They haven't been saved.")).arg(quoted(entry->title))
            : QString(Text::tr("Discard the new credential? It hasn't been saved."));
        ConfirmDialog dialog(Text::tr("Discard changes?"), message, Text::tr("Discard"), this, Text::tr("Keep editing"));
        if (dialog.exec() != QDialog::Accepted) {
            return false;  // keep editing (the focus goes back to where it was)
        }
    }
    closeEditor();
    return true;
}

void VaultScreen::openEditor() {
    crossFade(detailStack_);   // the details fade into the form
    detail_->hidePassword();
    detailStack_->setCurrentWidget(editor_);
    editorOpen_ = true;
}

void VaultScreen::closeEditor() {
    if (handOver_) {  // closed without saving the generator's password
        generator_->noteHandOver(Text::tr("Not saved"));
        handOver_ = false;
    }
    crossFade(detailStack_);  // the form fades back into the details
    editor_->clearAll();      // nothing typed stays behind in the hidden form
    editorOpen_ = false;
    editingId_ = 0;
    editorAnchorId_ = 0;
    detailStack_->setCurrentWidget(detail_);
    focusList();
}

void VaultScreen::showSavedEntry(std::int64_t id, bool inserted) {
    // The counts and the list, without the list's cross-fade (the row has its own animation).
    sidebar_->setData(vault_->categories, core::count_entries(vault_->entries));
    settings_->setCategories(vault_->categories);
    model_->setEntries(vault_->entries);
    updateHealth();  // a new or changed password is checked, and every card and count follows
    applyFilter(false);
    if (model_->rowOf(id) < 0) {
        // The view hides it (another category, Favorites, Recent, a search or a tag filter):
        // show everything, so you see where it went.
        search_->clear();  // the search and every filter
        if (tab_ != core::ListTab::All) {
            listTabs_->button(0)->click();
        }
        sidebar_->selectAllItems();
        applyFilter(false);
    }
    const int row = model_->rowOf(id);
    if (row < 0) {
        return;
    }
    selectEntry(id);
    if (inserted) {
        QList<qlonglong> below;  // they slide down to make room
        for (int r = row + 1; r < model_->rowCount(); ++r) {
            below.push_back(model_->index(r).data(EntryListModel::IdRole).toLongLong());
        }
        rowDelegate_->showInserted(id, below);
    }
}

bool VaultScreen::eventFilter(QObject* watched, QEvent* event) {
    // Watched widgets get events while this screen is still being built (e.g. when a layout is
    // set on the tab row), before the list exists: nothing to do until it does.
    if (list_ == nullptr) {
        return QWidget::eventFilter(watched, event);
    }
    if ((watched == listCard_ || watched == dashboard_)
        && (event->type() == QEvent::Move || event->type() == QEvent::Resize)) {
        emit bannerAreaChanged();
    }
    if (watched == list_ && event->type() == QEvent::KeyPress && handleListKey(static_cast<QKeyEvent*>(event))) {
        return true;
    }
    if (watched == search_) {
        if (event->type() == QEvent::FocusIn && search_->text().isEmpty()) {
            showSearchHistory();
        } else if (event->type() == QEvent::FocusOut) {
            rememberSearch();
            hideSearchHistory();
        } else if (event->type() == QEvent::KeyPress && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape
                   && searchHistory_ != nullptr && searchHistory_->isVisible()) {
            hideSearchHistory();  // the first Esc closes the list only
            return true;
        }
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
    // Dragging a row to rearrange it.
    if (watched == list_->viewport()) {
        const auto type = event->type();
        if (type == QEvent::MouseButtonPress) {
            const auto* mouse = static_cast<QMouseEvent*>(event);
            const QModelIndex index = list_->indexAt(mouse->position().toPoint());
            pressId_ = 0;
            if (mouse->button() == Qt::LeftButton && index.isValid()
                && !rowDelegate_->isHotSpot(list_->visualRect(index), index, mouse->position().toPoint())) {
                pressId_ = index.data(EntryListModel::IdRole).toLongLong();
                pressPos_ = mouse->position().toPoint();
            }
        } else if (type == QEvent::MouseMove && pressId_ != 0) {
            const auto* mouse = static_cast<QMouseEvent*>(event);
            const QPoint pos = mouse->position().toPoint();
            if (!dragging_ && (mouse->buttons() & Qt::LeftButton)
                && (pos - pressPos_).manhattanLength() >= QApplication::startDragDistance()) {
                QString why;
                if (canRearrange(&why)) {
                    startDrag();
                } else {
                    QToolTip::showText(mouse->globalPosition().toPoint(), why, list_);
                    pressId_ = 0;
                }
            }
            if (dragging_) {
                updateDrag(pos);
                return true;  // the list must not change its selection while dragging
            }
        } else if (type == QEvent::MouseButtonRelease) {
            if (dragging_) {
                finishDrag(true);  // uses pressId_, then clears it
                return true;
            }
            pressId_ = 0;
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

void VaultScreen::updateWelcome() {
    if (vault_ == nullptr) {
        detail_->welcome()->clear();
        return;
    }
    const std::int64_t now = QDateTime::currentSecsSinceEpoch();
    const core::VaultCounts counts = core::count_entries(vault_->entries);
    const core::VaultOverview overview = core::overview(vault_->entries);
    const auto entryById = [this](std::int64_t id) -> const core::Entry* {
        for (const core::Entry& entry : vault_->entries) {
            if (entry.id == id) {
                return &entry;
            }
        }
        return nullptr;
    };
    WelcomeData data;
    data.items = counts.all;
    data.favorites = counts.favorites;
    data.categories = vault_->categories.size();
    for (const std::int64_t id : overview.recently_used) {
        if (const core::Entry* entry = entryById(id)) {
            data.recentlyUsed.push_back({id, QString::fromStdString(entry->title),
                                         Text::tr("Used %1").arg(timeAgo(entry->last_used_at, now)),
                                         QString::fromStdString(entry->url)});
        }
    }
    for (const std::int64_t id : overview.recently_changed) {
        if (const core::Entry* entry = entryById(id)) {
            const QString when = timeAgo(entry->updated_at, now);
            const QString line = entry->created_at == entry->updated_at ? Text::tr("Added %1").arg(when) : Text::tr("Edited %1").arg(when);
            data.recentlyChanged.push_back({id, QString::fromStdString(entry->title),
                                            line,
                                            QString::fromStdString(entry->url)});
        }
    }
    for (const core::TagCount& tag : overview.top_tags) {
        data.topTags.push_back({QString::fromStdString(tag.tag), tag.count});
    }
    data.withoutPassword = overview.without_password;
    data.withoutWebsite = overview.without_website;
    data.uncategorized = overview.uncategorized;
    detail_->welcome()->setData(data);
}

void VaultScreen::showOnly(const std::string& filterText) {
    if (vault_ == nullptr) {
        return;
    }
    if (tab_ != core::ListTab::All) {
        listTabs_->button(0)->click();
    }
    sidebar_->selectAllItems();
    setSearchText(QString::fromStdString(filterText));  // the chip lights up with it
}

void VaultScreen::deleteEntry(std::int64_t id) {
    const core::Entry* entry = vault_ != nullptr ? findEntry(id) : nullptr;
    if (entry == nullptr) {
        return;
    }
    if (!confirmLeaveEditor()) {  // unsaved changes in the editor come first
        return;
    }
    const QString title = QString::fromStdString(entry->title);
    DeleteItemDialog dialog(title, window());
    if (dialog.exec() != QDialog::Accepted) {
        return;  // cancelled, before or during the countdown: nothing was deleted
    }

    // A picture of its row (if on screen) and the rows below, for the closing-up animation.
    QPixmap picture;
    QPoint at;
    QList<qlonglong> below;
    const int row = model_->rowOf(id);
    if (row >= 0) {
        const QRect rect = list_->visualRect(model_->index(row));
        if (rect.intersects(list_->viewport()->rect())) {
            picture = list_->viewport()->grab(rect);
            at = rect.topLeft();
        }
        for (int r = row + 1; r < model_->rowCount(); ++r) {
            below.push_back(model_->index(r).data(EntryListModel::IdRole).toLongLong());
        }
    }

    forgetUndo();  // one Undo at a time: an older pending delete happens now
    // Only hidden for now: it leaves the vault file when the Undo time is over (forgetUndo), so
    // Undo brings it back with its password without ever holding that password in memory.
    std::optional<core::RemovedEntry> removed = core::remove_entry(vault_->entries, id);
    if (!removed) {
        return;
    }
    pendingUndo_.clear();
    pendingUndo_.push_back(std::move(*removed));
    undoTimer_->start(kUndoMs);

    if (detail_->shownId() == id) {
        detail_->clear();
    }
    sidebar_->setData(vault_->categories, core::count_entries(vault_->entries));
    settings_->setCategories(vault_->categories);
    model_->setEntries(vault_->entries);
    updateHealth();       // the health cards and the Security Center forget it at once
    applyFilter(false);   // the row has its own animation
    rowDelegate_->showRemoved(picture, at, below);
    focusList();
    emit undoOffered(QString(Text::tr("Deleted %1.")).arg(quoted(title.toStdString())), kUndoMs);
}

void VaultScreen::undoDelete() {
    if (pendingUndo_.empty() || vault_ == nullptr) {
        return;
    }
    undoTimer_->stop();
    emit undoClosed();
    if (pendingUndo_.size() == 1) {
        const QString title = QString::fromStdString(pendingUndo_.front().entry.title);
        const std::int64_t id = core::restore_entry(vault_->entries, std::move(pendingUndo_.front()));
        pendingUndo_.clear();
        showSavedEntry(id, true); // back in its place, with the new-row glow
        emit notify(QString(Text::tr("Restored %1.")).arg(quoted(title.toStdString())));
        return;
    }
    const std::size_t count = pendingUndo_.size();
    const std::vector<std::int64_t> ids = core::restore_entries(vault_->entries, std::move(pendingUndo_));
    pendingUndo_.clear();
    refreshVault();
    selectIds(ids);  // back in their places, still selected
    emit notify(QString(Text::tr("Restored %1 credentials.")).arg(count));
}

void VaultScreen::forgetUndo() {
    undoTimer_->stop();
    if (!pendingUndo_.empty()) {
        std::vector<std::int64_t> ids;
        for (const core::RemovedEntry& removed : pendingUndo_) {
            ids.push_back(removed.entry.id);
        }
        pendingUndo_.clear();  // the items, with their passwords, are gone for good
        emit undoClosed();
        if (session_ != nullptr) {
            core::session::Status status = session_->delete_credentials(ids);  // all in one step
            if (status.code() == core::session::ErrorCode::NotFound) {  // one already gone: the rest one by one
                status = core::session::Status();
                for (const std::int64_t id : ids) {
                    const core::session::Status one = session_->delete_credential(id);
                    if (!one.ok() && one.code() != core::session::ErrorCode::NotFound) {
                        status = one;
                    }
                }
            }
            if (!status.ok()) {
                saved(status);
            }
        }
    }
}

// --- Saving to the vault file (M16) ---

bool VaultScreen::saved(const core::session::Status& status) {
    if (status.ok()) {
        return true;
    }
    emit notify(QString(Text::tr("Couldn't save that change: %1")).arg(errorText(status)));
    resyncFromSession();  // back to what the file holds
    refreshVault();
    return false;
}

void VaultScreen::resyncFromSession() {
    if (vault_ == nullptr || session_ == nullptr) {
        return;
    }
    *vault_ = session_->data();
    for (const core::RemovedEntry& removed : pendingUndo_) {  // still hidden until the Undo time is over
        const std::int64_t hidden = removed.entry.id;
        vault_->entries.erase(std::remove_if(vault_->entries.begin(), vault_->entries.end(),
                                             [hidden](const core::Entry& e) { return e.id == hidden; }),
                              vault_->entries.end());
    }
}

bool VaultScreen::saveCredential(std::int64_t id, std::optional<std::string_view> password, std::size_t position) {
    const core::Entry* entry = findEntry(id);
    if (session_ == nullptr || entry == nullptr) {
        return false;
    }
    if (password) {
        checks_.erase(id);  // a new password: checked again (updateHealth queues it)
        checkedDate_.erase(id);
    }
    if (!saved(session_->save_credential(*entry, password, position))) {
        return false;
    }
    requestSiteIcons();  // a new or changed website gets its icon at once
    return true;
}

void VaultScreen::saveCredentialOrder() {
    if (session_ == nullptr) {
        return;
    }
    forgetUndo();  // the file's order lists every credential: a pending delete is done first
    std::vector<std::int64_t> ids;
    for (const core::Entry& entry : vault_->entries) {
        ids.push_back(entry.id);
    }
    saved(session_->save_credential_order(ids));
}

void VaultScreen::saveCategoryOrder() {
    if (session_ == nullptr) {
        return;
    }
    std::vector<std::int64_t> ids;
    for (const core::Category& category : vault_->categories) {
        ids.push_back(category.id);
    }
    saved(session_->save_category_order(ids));
}

void VaultScreen::savePresets() {
    if (session_ == nullptr) {
        return;
    }
    std::vector<core::GeneratorPreset> presets;
    for (const SavedRules& rules : generator_->savedRules()) {
        presets.push_back(toPreset(rules));
    }
    saved(session_->save_presets(presets));
}

// --- Vault health (R4) ---

void VaultScreen::startAudit() {
    checks_.clear();
    checkedDate_.clear();
    unreadable_.clear();  // a new scan tries the damaged ones again
    auditQueue_.clear();
    if (!core::crypto::SecureKey::generate(auditKey_).ok()) {
        auditKey_.wipe();  // no key: no fingerprints; the cards say nothing was checked
    }
    updateHealth();
}

void VaultScreen::auditStep() {
    if (session_ == nullptr || vault_ == nullptr || auditKey_.empty()) {
        auditTimer_->stop();
        return;
    }
    constexpr int kPerStep = 4;  // scoring takes a few ms each: small steps keep the window smooth
    for (int done = 0; done < kPerStep && !auditQueue_.empty(); ++done) {
        const std::int64_t id = auditQueue_.back();
        auditQueue_.pop_back();
        const core::Entry* entry = findEntry(id);
        if (entry == nullptr || !entry->has_password) {
            continue;
        }
        core::SecretBytes bytes;
        if (!session_->password_of(id, bytes).ok()) {
            bytes.clear();
            unreadable_.insert(id);  // could not be decrypted: Data integrity says so
            checkedDate_[id] = entry->password_changed_at;
            continue;
        }
        const std::string_view password(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        const std::optional<core::Fingerprint> fingerprint = core::password_fingerprint(auditKey_, password);
        const core::StrengthReport strength =
            passwordScorer().score(password, {entry->title, entry->username, entry->url});
        bytes.clear();  // wiped now; only the level and the fingerprint stay
        if (fingerprint) {
            checks_[id] = core::PasswordCheck{strength.strength, *fingerprint};
            checkedDate_[id] = entry->password_changed_at;
        }
    }
    if (auditQueue_.empty()) {
        auditTimer_->stop();
    }
    updateHealth();
}

void VaultScreen::updateHealth() {
    if (vault_ == nullptr) {
        return;
    }
    // Forget checks for credentials gone or without a password; queue new or changed passwords.
    std::unordered_map<std::int64_t, const core::Entry*> live;
    for (const core::Entry& entry : vault_->entries) {
        live[entry.id] = &entry;
    }
    const auto isStale = [this, &live](std::int64_t id) {
        const auto found = live.find(id);
        return found == live.end() || !found->second->has_password
               || checkedDate_[id] != found->second->password_changed_at;
    };
    for (auto it = checks_.begin(); it != checks_.end();) {
        if (isStale(it->first)) {
            checkedDate_.erase(it->first);
            it = checks_.erase(it);
        } else {
            ++it;
        }
    }
    for (auto it = unreadable_.begin(); it != unreadable_.end();) {  // a new password may be readable
        if (isStale(*it)) {
            checkedDate_.erase(*it);
            it = unreadable_.erase(it);
        } else {
            ++it;
        }
    }
    if (!auditKey_.empty()) {
        for (auto it = vault_->entries.rbegin(); it != vault_->entries.rend(); ++it) {  // top of the list first
            if (it->has_password && checks_.count(it->id) == 0 && unreadable_.count(it->id) == 0
                && std::find(auditQueue_.begin(), auditQueue_.end(), it->id) == auditQueue_.end()) {
                auditQueue_.push_back(it->id);
            }
        }
        if (!auditQueue_.empty() && !auditTimer_->isActive()) {
            auditTimer_->start();
        }
    }
    const std::int64_t now = QDateTime::currentSecsSinceEpoch();
    report_ = core::audit_vault(vault_->entries, checks_, now, unreadable_);
    const bool checking = !auditQueue_.empty();

    // is:weak / is:fair / is:reused follow what the check found; the list is redone only when
    // the search uses them and the answer changed.
    auto flags = std::make_shared<const core::PasswordFlags>(core::password_flags(report_));
    if (passwordFlags_ == nullptr || *passwordFlags_ != *flags) {
        passwordFlags_ = std::move(flags);
        if (core::search_query(currentFilter()).uses_password_flags()) {
            applyFilter(false);
        }
    }

    HealthState state;
    state.score = overallScore();  // 100 only when nothing at all needs a look (M17)
    state.checking = checking;
    state.issues = report_.issues();
    state.master = masterStrength_;
    state.autoLockMinutes = autoLockMinutes_;
    healthCard_->setState(state);
    insightsCard_->setReport(report_, checking);
    if (const core::Entry* shown = findEntry(detail_->shownId())) {
        showSecurityTab(*shown, false);  // D1: its strength and reuse as the check goes on
    }
    if (pages_->currentWidget() == security_) {  // a hidden Security Center is filled when it is opened
        showSecurityState();
    }
}

void VaultScreen::showSecurityState() {
    if (vault_ == nullptr) {
        return;
    }
    SecurityState state;
    state.report = report_;
    state.report.score = overallScore();
    state.master = masterStrength_;
    state.autoLockMinutes = autoLockMinutes_;
    state.recoveryKey = session_ != nullptr && session_->has_recovery_key();
    state.lastBackupAt = session_ != nullptr && session_->is_unlocked() ? session_->settings().last_backup_at : 0;
    security_->setState(state);
}

std::optional<int> VaultScreen::overallScore() const {
    const bool open = session_ != nullptr && session_->is_unlocked();
    const core::SecurityChecks checks = core::security_checks(report_, masterStrength_, autoLockMinutes_,
                                                              open && session_->has_recovery_key());
    const std::int64_t lastBackup = open ? session_->settings().last_backup_at : 0;
    return core::overall_score(report_, checks, core::backup_check(lastBackup, QDateTime::currentSecsSinceEpoch()));
}

void VaultScreen::recoveryKeyChanged() {
    settings_->setRecoveryKey(session_ != nullptr && session_->has_recovery_key());
    if (pages_->currentWidget() == security_) {
        showSecurityState();
    }
}

void VaultScreen::openSecurity() {
    sidebar_->select(SidebarSelection{SidebarSelection::Kind::Security, 0});
}

void VaultScreen::review(const QString& filter) {
    showOnly(filter.toStdString());  // All Items, with the search (and its chip) set to it
    focusList();
}

// --- Several at once (X1) ---

std::vector<std::int64_t> VaultScreen::selectedIds() const {
    std::vector<std::int64_t> ids;
    for (int row = 0; row < model_->rowCount(); ++row) {  // the list's order, not the click order
        const QModelIndex index = model_->index(row);
        if (model_->entryAt(row) != nullptr && list_->selectionModel()->isSelected(index)) {
            ids.push_back(index.data(EntryListModel::IdRole).toLongLong());
        }
    }
    return ids;
}

void VaultScreen::selectIds(const std::vector<std::int64_t>& ids) {
    QItemSelection selection;
    int first = -1;
    for (const std::int64_t id : ids) {
        const int row = model_->rowOf(id);
        if (row >= 0) {
            selection.select(model_->index(row), model_->index(row));
            first = first < 0 ? row : std::min(first, row);
        }
    }
    {
        const QSignalBlocker block(list_->selectionModel());
        list_->selectionModel()->clearSelection();
        list_->selectionModel()->select(selection, QItemSelectionModel::Select);
        if (first >= 0) {
            list_->selectionModel()->setCurrentIndex(model_->index(first), QItemSelectionModel::NoUpdate);
            list_->scrollTo(model_->index(first));
        }
    }
    list_->viewport()->update();
    onEntrySelectionChanged();  // the panel or the details follow
}

void VaultScreen::showSelection(const std::vector<std::int64_t>& ids) {
    std::vector<const core::Entry*> chosen;
    for (const std::int64_t id : ids) {
        if (const core::Entry* entry = findEntry(id)) {
            chosen.push_back(entry);
        }
    }
    detail_->hidePassword();
    selectionPanel_->setSelection(chosen, vault_->categories);
    if (detailStack_->currentWidget() != selectionPanel_) {
        crossFade(detailStack_);  // the details fade into the panel
        detailStack_->setCurrentWidget(selectionPanel_);
    }
}

void VaultScreen::deleteSelected() {
    const std::vector<std::int64_t> ids = selectedIds();
    if (vault_ == nullptr || ids.size() < 2) {
        return;
    }
    QStringList titles;
    for (const std::int64_t id : ids) {
        titles << QString::fromStdString(findEntry(id)->title);
    }
    DeleteItemDialog dialog(titles, window());
    if (dialog.exec() != QDialog::Accepted) {
        return;  // cancelled, before or during the countdown: nothing was deleted
    }
    forgetUndo();  // one Undo at a time: an older pending delete happens now
    // Only hidden for now; they leave the vault file when the Undo time is over (forgetUndo).
    pendingUndo_ = core::remove_entries(vault_->entries, ids);
    undoTimer_->start(kUndoMs);
    {
        const QSignalBlocker block(list_->selectionModel());
        list_->selectionModel()->clearSelection();
    }
    crossFade(detailStack_);
    detailStack_->setCurrentWidget(detail_);
    selectionPanel_->clear();
    detail_->clear();
    refreshVault();
    focusList();
    emit undoOffered(QString(Text::tr("Deleted %1 credentials.")).arg(titles.size()), kUndoMs);
}

void VaultScreen::moveSelected(std::optional<std::int64_t> category) {
    const std::vector<std::int64_t> ids = selectedIds();
    if (vault_ == nullptr || session_ == nullptr || ids.empty()) {
        return;
    }
    const std::vector<std::int64_t> changed =
        core::move_entries(vault_->entries, ids, category, QDateTime::currentSecsSinceEpoch());
    if (changed.empty()) {
        return;
    }
    std::vector<core::Entry> details;
    for (const std::int64_t id : changed) {
        details.push_back(*findEntry(id));
    }
    if (!saved(session_->save_credentials(details))) {  // all of them, or none
        return;
    }
    refreshVault();
    selectIds(ids);  // those the view still shows stay selected
    const QString where = category ? QString::fromStdString(findCategory(*category)->name) : QString(Text::tr("Uncategorized"));
    emit notify(Text::tr("Moved %n credential(s) to %1.", nullptr, static_cast<int>(changed.size())).arg(where));
}

void VaultScreen::favoriteSelected(bool favorite) {
    const std::vector<std::int64_t> ids = selectedIds();
    if (vault_ == nullptr || session_ == nullptr || ids.empty()) {
        return;
    }
    const std::vector<std::int64_t> changed = core::set_favorites(vault_->entries, ids, favorite);
    if (changed.empty()) {
        return;
    }
    std::vector<core::Entry> details;
    for (const std::int64_t id : changed) {
        details.push_back(*findEntry(id));
    }
    if (!saved(session_->save_credentials(details))) {
        return;
    }
    refreshVault();
    selectIds(ids);
    emit notify(QString(favorite ? Text::tr("Added %1 to Favorites.") : Text::tr("Removed %1 from Favorites."))
                    .arg(credentialsCount(static_cast<qsizetype>(changed.size()))));
}

std::optional<std::string> VaultScreen::passwordOf(std::int64_t id) {
    if (session_ == nullptr) {
        return std::nullopt;
    }
    core::SecretBytes bytes;
    const core::session::Status status = session_->password_of(id, bytes);
    if (!status.ok()) {
        if (status.code() != core::session::ErrorCode::NoPassword) {
            emit notify(QString(Text::tr("Couldn't read that password: %1")).arg(errorText(status)));
        }
        return std::nullopt;
    }
    const auto& buffer = bytes.buffer();
    return std::string(buffer.begin(), buffer.end());  // `bytes` wipes itself; the caller wipes this
}

}  // namespace vault::ui
