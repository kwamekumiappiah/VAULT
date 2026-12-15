#include "ui/entry_list_model.h"

#include <utility>

namespace vault::ui {

EntryListModel::EntryListModel(QObject* parent) : QAbstractListModel(parent) {}

void EntryListModel::setEntries(std::vector<core::Entry> entries) {
    beginResetModel();
    entries_ = std::move(entries);
    rebuildVisibleRows();
    endResetModel();
}

void EntryListModel::setFilter(core::EntryFilter filter) {
    beginResetModel();
    filter_ = std::move(filter);
    rebuildVisibleRows();
    endResetModel();
}

void EntryListModel::clear() {
    beginResetModel();
    entries_.clear();
    entries_.shrink_to_fit();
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

int EntryListModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(visible_.size());
}

QVariant EntryListModel::data(const QModelIndex& index, int role) const {
    const core::Entry* entry = entryAt(index.row());
    if (!index.isValid() || entry == nullptr) {
        return {};
    }
    if (role == Qt::DisplayRole) {
        return QString::fromStdString(entry->title) + '\n' + QString::fromStdString(entry->username);
    }
    return {};
}

void EntryListModel::rebuildVisibleRows() {
    visible_.clear();
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        if (core::matches(entries_[i], filter_)) {
            visible_.push_back(i);
        }
    }
}

}  // namespace vault::ui
