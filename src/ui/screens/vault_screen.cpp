#include "ui/screens/vault_screen.h"

#include <QHBoxLayout>
#include <QItemSelectionModel>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QPushButton>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <utility>

#include "ui/entry_list_model.h"
#include "ui/widgets/entry_detail.h"

namespace vault::ui {

VaultScreen::VaultScreen(QWidget* parent) : QWidget(parent) {
    // --- Left: sidebar ---
    auto* sidebarPanel = new QWidget(this);
    sidebarPanel->setObjectName("sidebarPanel");
    sidebarPanel->setMinimumWidth(180);

    auto* appTitle = new QLabel("VAULT", sidebarPanel);
    appTitle->setObjectName("sidebarTitle");

    sidebar_ = new QListWidget(sidebarPanel);
    auto* lockButton = new QPushButton("Lock", sidebarPanel);

    auto* sidebarLayout = new QVBoxLayout(sidebarPanel);
    sidebarLayout->addWidget(appTitle);
    sidebarLayout->addWidget(sidebar_, 1);
    sidebarLayout->addWidget(lockButton);

    // --- Middle: search + list ---
    auto* listPanel = new QWidget(this);
    listPanel->setMinimumWidth(260);

    search_ = new QLineEdit(listPanel);
    search_->setPlaceholderText("Search (Ctrl+F)");
    search_->setClearButtonEnabled(true);

    model_ = new EntryListModel(this);
    listStack_ = new QStackedWidget(listPanel);
    list_ = new QListView(listStack_);
    list_->setModel(model_);
    list_->setSelectionMode(QAbstractItemView::SingleSelection);
    emptyLabel_ = new QLabel(listStack_);
    emptyLabel_->setObjectName("hint");
    emptyLabel_->setAlignment(Qt::AlignCenter);
    listStack_->addWidget(list_);
    listStack_->addWidget(emptyLabel_);

    auto* listLayout = new QVBoxLayout(listPanel);
    listLayout->addWidget(search_);
    listLayout->addWidget(listStack_, 1);

    // --- Right: detail ---
    detail_ = new EntryDetail(this);

    // --- The three panes, resizable ---
    auto* splitter = new QSplitter(Qt::Horizontal, this);
    splitter->addWidget(sidebarPanel);
    splitter->addWidget(listPanel);
    splitter->addWidget(detail_);
    splitter->setChildrenCollapsible(false);
    splitter->setStretchFactor(2, 1);  // the detail pane gets the extra space
    splitter->setSizes({200, 320, 480});

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(splitter);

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
