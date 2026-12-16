#include "ui/screens/vault_screen.h"

#include <QColor>
#include <QFrame>
#include <QHBoxLayout>
#include <QItemSelectionModel>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QPushButton>
#include <QResizeEvent>
#include <QShortcut>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QTime>
#include <QVBoxLayout>
#include <string>
#include <utility>

#include "core/categories.h"
#include "core/vault_stats.h"
#include "ui/dialogs/category_dialog.h"
#include "ui/dialogs/confirm_dialog.h"
#include "ui/entry_list_model.h"
#include "ui/icons.h"
#include "ui/palette.h"
#include "ui/theme.h"
#include "ui/widgets/entry_detail.h"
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

    // --- List card: search + list ---
    QFrame* listCard = makeCard(this);
    listCard->setMinimumWidth(320);

    search_ = new QLineEdit(listCard);
    search_->setPlaceholderText("Search credentials...   (Ctrl+F)");
    search_->setClearButtonEnabled(true);
    search_->addAction(icon("search", QColor(palette::kTextMuted), 16), QLineEdit::LeadingPosition);

    model_ = new EntryListModel(this);
    listStack_ = new QStackedWidget(listCard);
    list_ = new QListView(listStack_);
    list_->setModel(model_);
    list_->setSelectionMode(QAbstractItemView::SingleSelection);
    emptyLabel_ = new QLabel(listStack_);
    emptyLabel_->setObjectName("hint");
    emptyLabel_->setAlignment(Qt::AlignCenter);
    listStack_->addWidget(list_);
    listStack_->addWidget(emptyLabel_);

    auto* listLayout = new QVBoxLayout(listCard);
    listLayout->setContentsMargins(14, 14, 14, 14);
    listLayout->setSpacing(10);
    listLayout->addWidget(search_);
    listLayout->addWidget(listStack_, 1);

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
    connect(list_->selectionModel(), &QItemSelectionModel::currentChanged,
            this, &VaultScreen::onCurrentEntryChanged);

    connect(detail_, &EntryDetail::copyUsernameRequested, this, [this] {
        if (const core::Entry* e = currentEntry()) {
            emit copyRequested(QString::fromStdString(e->username), false, "Username");
        }
    });
    connect(detail_, &EntryDetail::copyPasswordRequested, this, [this] {
        if (const core::Entry* e = currentEntry()) {
            emit copyRequested(QString::fromStdString(e->password), true, "Password");
        }
    });
    connect(detail_, &EntryDetail::copyUrlRequested, this, [this] {
        if (const core::Entry* e = currentEntry()) {
            emit copyRequested(QString::fromStdString(e->url), false, "Website");
        }
    });
    connect(detail_, &EntryDetail::revealPasswordRequested, this, [this] {
        if (const core::Entry* e = currentEntry()) {
            detail_->revealPassword(QString::fromStdString(e->password));
        }
    });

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
    filter_ = core::EntryFilter{};
    refreshVault();
}

void VaultScreen::clearSensitiveData() {
    const QSignalBlocker blockSearch(search_);
    model_->clear();
    detail_->clear();
    search_->clear();
    sidebar_->clear();
    vault_ = nullptr;
    filter_ = core::EntryFilter{};
    emptyLabel_->clear();
    listStack_->setCurrentWidget(list_);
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
    filter_.favorites_only = selection.kind == Kind::Favorites;
    filter_.uncategorized_only = selection.kind == Kind::Uncategorized;
    if (selection.kind == Kind::Category) {
        filter_.category_id = static_cast<std::int64_t>(selection.categoryId);
    } else {
        filter_.category_id.reset();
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
    filter_.query = text.trimmed().toStdString();
    applyFilter();
}

void VaultScreen::onCurrentEntryChanged(const QModelIndex& current) {
    const core::Entry* entry = model_->entryAt(current.row());
    if (entry == nullptr) {
        detail_->clear();
        return;
    }
    detail_->showEntry(*entry, categoryName(entry->category_id));
}

void VaultScreen::applyFilter() {
    model_->setFilter(filter_);
    detail_->clear();  // resetting the model drops the selection

    if (model_->rowCount() == 0) {
        emptyLabel_->setText(!filter_.query.empty() ? "No items match your search."
                             : filter_.favorites_only ? "No favorites yet."
                                                      : "No items in this category yet.");
        listStack_->setCurrentWidget(emptyLabel_);
    } else {
        listStack_->setCurrentWidget(list_);
    }
}

const core::Entry* VaultScreen::currentEntry() const {
    return model_->entryAt(list_->currentIndex().row());
}

void VaultScreen::refreshVault() {
    if (vault_ == nullptr) {
        return;
    }
    sidebar_->setData(vault_->categories, core::count_entries(vault_->entries));
    model_->setEntries(vault_->entries);  // the list keeps its own copy
    applySelection(sidebar_->selection());  // re-filters (and falls back to All Items if needed)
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

}  // namespace vault::ui
