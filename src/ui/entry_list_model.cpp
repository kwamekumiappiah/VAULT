#include "ui/entry_list_model.h"

#include <utility>

#include "core/url.h"

namespace vault::ui {

EntryListModel::EntryListModel(QObject* parent) : QAbstractListModel(parent) {}

void EntryListModel::setEntries(std::vector<core::Entry> entries) {
    beginResetModel();
    entries_ = std::move(entries);
    rebuildVisibleRows();
    endResetModel();
}

void EntryListModel::setCategories(const std::vector<core::Category>& categories) {
    beginResetModel();
    categories_.clear();
    for (const core::Category& category : categories) {
        categories_[category.id] = {QString::fromStdString(category.name), QString::fromStdString(category.icon)};
    }
    endResetModel();
}

void EntryListModel::setView(core::EntryFilter filter, core::ListTab tab, core::SortOrder sort) {
    beginResetModel();
    filter_ = std::move(filter);
    tab_ = tab;
    sort_ = sort;
    rebuildVisibleRows();
    endResetModel();
}

void EntryListModel::clear() {
    beginResetModel();
    entries_.clear();
    entries_.shrink_to_fit();
    categories_.clear();
    visible_.clear();
    filter_ = core::EntryFilter{};
    endResetModel();
}

const core::Entry* EntryListModel::entryAt(int row) const {
    if (row < 0 || static_cast<std::size_t>(row) >= visible_.size()) {
        return nullptr;
    }
    return &entries_[visible_[static_cast<std::size_t>(row)]];
}

int EntryListModel::rowOf(std::int64_t id) const {
    for (std::size_t row = 0; row < visible_.size(); ++row) {
        if (entries_[visible_[row]].id == id) {
            return static_cast<int>(row);
        }
    }
    return -1;
}

int EntryListModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(visible_.size());
}

QVariant EntryListModel::data(const QModelIndex& index, int role) const {
    const core::Entry* entry = entryAt(index.row());
    if (!index.isValid() || entry == nullptr) {
        return {};
    }
    // Never the password: the list only shows what is safe to see at a glance.
    switch (role) {
    case Qt::DisplayRole:
    case Qt::AccessibleTextRole:
    case TitleRole:
        return QString::fromStdString(entry->title);
    case IdRole:
        return QVariant::fromValue<qlonglong>(entry->id);
    case DomainRole: {
        // The website; else the username; else the description.
        const std::string domain = core::display_domain(entry->url);
        if (!domain.empty()) {
            return QString::fromStdString(domain);
        }
        return QString::fromStdString(!entry->username.empty() ? entry->username : entry->subtitle);
    }
    case CategoryNameRole:
    case CategoryIconRole: {
        // An item without a category gets an "Uncategorized" chip, with the sidebar's inbox icon.
        const auto it = entry->category_id ? categories_.find(*entry->category_id) : categories_.end();
        if (it == categories_.end()) {
            return role == CategoryNameRole ? QStringLiteral("Uncategorized") : QStringLiteral("inbox");
        }
        return role == CategoryNameRole ? it->second.name : it->second.icon;
    }
    case FavoriteRole:
        return entry->favorite;
    default:
        return {};
    }
}

void EntryListModel::rebuildVisibleRows() {
    visible_ = core::arrange(entries_, filter_, tab_, sort_);
}

}  // namespace vault::ui
