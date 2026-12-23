#pragma once

#include <QAbstractListModel>
#include <QString>
#include <cstddef>
#include <cstdint>
#include <map>
#include <vector>

#include "core/entry.h"
#include "core/entry_filter.h"
#include "core/entry_list.h"
#include "core/search.h"

namespace vault::ui {

// Holds the unlocked entries and exposes the ones to list, in order, to a QListView.
// What to list and in what order is decided by core::arrange() (filter, tab, sort).
class EntryListModel : public QAbstractListModel {
    Q_OBJECT

public:
    // What the row delegate reads for each row.
    enum Role {
        IdRole = Qt::UserRole + 1,
        TitleRole,         // QString
        DomainRole,        // QString: the website's host, e.g. "mail.example.com"
    WebsiteRole,       // QString: the Website field as typed (W2: for its icon)
        CategoryNameRole,  // QString, empty = no category
        CategoryIconRole,  // QString: Lucide icon name
        FavoriteRole,      // bool
        // While searching: the letters to mark, as a QVariantList of QPoint(first, count) in
        // the QString (empty when not searching).
        TitleMarksRole,
        DomainMarksRole,   // in the DomainRole text
        FoundInRole,       // QString: "Found in notes" when the match is in a field the row doesn't show
        // Grouped search (fields chosen): a section heading row, e.g. "In notes" with its count.
        IsHeaderRole,      // bool
        HeaderTextRole,    // QString: "In notes"
        HeaderCountRole,   // int
    };

    explicit EntryListModel(QObject* parent = nullptr);

    // Shared with the command palette, so both describe an item the same way:
    // the second line under a title (website host, else username, else description) ...
    static QString secondLineOf(const core::Entry& entry);
    // ... and "Found in notes" when a word matched only in a field that line doesn't show
    // (never the text found there). Empty if the title or the second line shows the match.
    static QString foundInOf(const core::Entry& entry, const core::SearchResult& result);

    void setEntries(std::vector<core::Entry> entries);
    void setCategories(const std::vector<core::Category>& categories);
    void setView(core::EntryFilter filter, core::ListTab tab, core::SortOrder sort);
    void clear();  // removes every entry (used on lock)

    Qt::ItemFlags flags(const QModelIndex& index) const override;  // headings can't be chosen

    // True while the list is split into "In title" / "In notes" ... sections (a search with
    // fields chosen). An entry can then be listed more than once.
    bool grouped() const { return grouped_; }

    // The entry shown at `row`, or nullptr if there is none (or it is a heading).
    const core::Entry* entryAt(int row) const;
    // The row showing the entry with this id, or -1.
    int rowOf(std::int64_t id) const;

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;

private:
    void rebuildVisibleRows();
    QString categoryNameOf(const core::Entry& entry) const;  // "" if none

    struct CategoryLook {
        QString name;
        QString icon;
    };

    std::vector<core::Entry> entries_;
    std::map<std::int64_t, CategoryLook> categories_;
    std::vector<core::Category> categoryList_;  // for searching by category name
    core::SearchQuery query_;                   // the search, read once per change of view
    std::vector<std::size_t> visible_;  // positions in entries_, in display order (kHeading: a heading)
    std::vector<core::SearchField> rowGroup_;  // grouped: each row's section (empty when not grouped)
    std::vector<int> headingCount_;            // grouped: for heading rows, how many entries follow
    bool grouped_ = false;
    core::EntryFilter filter_;
    core::ListTab tab_ = core::ListTab::All;
    core::SortOrder sort_ = core::SortOrder::NameAscending;
};

}  // namespace vault::ui
