#pragma once

#include <QAbstractListModel>
#include <cstddef>
#include <vector>

#include "core/entry.h"
#include "core/entry_filter.h"

namespace vault::ui {

// Holds the unlocked entries and exposes the ones that pass the current filter
// to a QListView. Filtering itself is core::matches().
class EntryListModel : public QAbstractListModel {
    Q_OBJECT

public:
    explicit EntryListModel(QObject* parent = nullptr);

    void setEntries(std::vector<core::Entry> entries);
    void setFilter(core::EntryFilter filter);
    void clear();  // removes every entry (used on lock)

    // The entry shown at `row`, or nullptr if there is none.
    const core::Entry* entryAt(int row) const;

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;

private:
    void rebuildVisibleRows();

    std::vector<core::Entry> entries_;
    std::vector<std::size_t> visible_;  // positions in entries_ that pass the filter
    core::EntryFilter filter_;
};

}  // namespace vault::ui
