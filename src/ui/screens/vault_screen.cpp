#include "ui/screens/vault_screen.h"

#include <QColor>
#include <QFrame>
#include <QHBoxLayout>
#include <QItemSelectionModel>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QPushButton>
#include <QResizeEvent>
#include <QShortcut>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <utility>

#include "ui/entry_list_model.h"
#include "ui/icons.h"
#include "ui/palette.h"
#include "ui/theme.h"
#include "ui/widgets/entry_detail.h"

namespace vault::ui {

namespace {

constexpr int kSidebarWidth = 270;
constexpr int kDashboardWidth = 320;
constexpr int kShowDashboardFrom = 1380;  // narrower than this: the dashboard column hides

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
    // --- Sidebar ---
    auto* sidebarPanel = new QWidget(this);
    sidebarPanel->setObjectName("sidebarPanel");
    sidebarPanel->setFixedWidth(kSidebarWidth);

    auto* logo = new QLabel(sidebarPanel);
    logo->setPixmap(iconPixmap("shield", QColor(palette::kColorPrimary), 48));
    logo->setAlignment(Qt::AlignCenter);

    auto* wordmark = new QLabel("VAULT", sidebarPanel);
    wordmark->setFont(wordmarkFont(18));
    wordmark->setAlignment(Qt::AlignCenter);

    auto* tagline = new QLabel("Password Manager", sidebarPanel);
    tagline->setObjectName("subtitle");
    tagline->setAlignment(Qt::AlignCenter);

    sidebar_ = new QListWidget(sidebarPanel);

    auto* lockButton = new QPushButton("Lock Vault", sidebarPanel);
    lockButton->setIcon(icon("lock", QColor(palette::kTextSecondary), 16));

    auto* sidebarLayout = new QVBoxLayout(sidebarPanel);
    sidebarLayout->setContentsMargins(18, 22, 18, 18);
    sidebarLayout->setSpacing(4);
    sidebarLayout->addWidget(logo);
    sidebarLayout->addSpacing(4);
    sidebarLayout->addWidget(wordmark);
    sidebarLayout->addWidget(tagline);
    sidebarLayout->addSpacing(24);
    sidebarLayout->addWidget(sidebar_, 1);
    sidebarLayout->addWidget(lockButton);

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
    layout->addWidget(sidebarPanel);
    layout->addLayout(mainArea, 1);

    // --- Wiring ---
    connect(sidebar_, &QListWidget::currentRowChanged, this, &VaultScreen::onCategoryRowChanged);
    connect(search_, &QLineEdit::textChanged, this, &VaultScreen::onSearchTextChanged);
    connect(list_->selectionModel(), &QItemSelectionModel::currentChanged,
            this, &VaultScreen::onCurrentEntryChanged);
    connect(lockButton, &QPushButton::clicked, this, &VaultScreen::lockRequested);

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

void VaultScreen::loadVault(std::vector<core::Category> categories,
                            std::vector<core::Entry> entries) {
    categories_ = std::move(categories);
    model_->setEntries(std::move(entries));

    {
        const QSignalBlocker blockSidebar(sidebar_);
        const QSignalBlocker blockSearch(search_);
        sidebar_->clear();
        sidebar_->addItem("All items");  // no category id = All items
        for (const auto& c : categories_) {
            auto* item = new QListWidgetItem(QString::fromStdString(c.name), sidebar_);
            item->setData(Qt::UserRole, QVariant::fromValue<qlonglong>(c.id));
        }
        sidebar_->setCurrentRow(0);
        search_->clear();
    }

    filter_ = core::EntryFilter{};
    applyFilter();
}

void VaultScreen::clearSensitiveData() {
    const QSignalBlocker blockSidebar(sidebar_);
    const QSignalBlocker blockSearch(search_);
    model_->clear();
    detail_->clear();
    search_->clear();
    sidebar_->clear();
    categories_.clear();
    filter_ = core::EntryFilter{};
    emptyLabel_->clear();
    listStack_->setCurrentWidget(list_);
}

void VaultScreen::hideRevealedPassword() {
    detail_->hidePassword();
}

void VaultScreen::setGlobalSearch(const QString& text) {
    if (sidebar_->count() > 0 && sidebar_->currentRow() != 0) {
        sidebar_->setCurrentRow(0);  // whole vault: switch to All items
    }
    search_->setText(text);          // filters through onSearchTextChanged
}

void VaultScreen::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    dashboard_->setVisible(event->size().width() >= kShowDashboardFrom);
}

void VaultScreen::onCategoryRowChanged(int row) {
    const QListWidgetItem* item = sidebar_->item(row);
    if (item == nullptr) {
        return;
    }
    const QVariant id = item->data(Qt::UserRole);
    filter_.category_id = id.isValid() ? std::optional<std::int64_t>(id.toLongLong()) : std::nullopt;
    applyFilter();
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
        emptyLabel_->setText(filter_.query.empty() ? "No items in this category."
                                                   : "No items match your search.");
        listStack_->setCurrentWidget(emptyLabel_);
    } else {
        listStack_->setCurrentWidget(list_);
    }
}

const core::Entry* VaultScreen::currentEntry() const {
    return model_->entryAt(list_->currentIndex().row());
}

QString VaultScreen::categoryName(std::optional<std::int64_t> id) const {
    if (!id) {
        return {};
    }
    for (const auto& c : categories_) {
        if (c.id == *id) {
            return QString::fromStdString(c.name);
        }
    }
    return {};
}

}  // namespace vault::ui
