#include "ui/entry_list_model.h"
#include "ui/text.h"

#include <QPoint>
#include <QStringList>
#include <QVariantList>
#include <utility>

#include "core/url.h"

namespace vault::ui {

namespace {

constexpr std::size_t kHeading = static_cast<std::size_t>(-1);  // a visible_ value: a heading row

// The row's second line: the website's host; else the username; else the description. Also
// which field that is, so a match there needs no "Found in" label.
std::pair<std::string, core::SearchField> secondLine(const core::Entry& entry) {
    const std::string domain = core::display_domain(entry.url);
    if (!domain.empty()) {
        return {domain, core::SearchField::Website};
    }
    if (!entry.username.empty()) {
        return {entry.username, core::SearchField::Username};
    }
    return {entry.subtitle, core::SearchField::Subtitle};
}

// Byte ranges of UTF-8 text -> QPoint(first, count) in the QString made from it.
QVariantList marks(const std::string& text, const std::vector<std::pair<std::size_t, std::size_t>>& ranges) {
    QVariantList out;
    for (const auto& range : ranges) {
        const int first = static_cast<int>(QString::fromUtf8(text.data(), static_cast<qsizetype>(range.first)).size());
        const int last = static_cast<int>(QString::fromUtf8(text.data(), static_cast<qsizetype>(range.second)).size());
        out.push_back(QPoint(first, last - first));
    }
    return out;
}

QString fieldName(core::SearchField field) {
    return QString::fromLatin1(core::field_name(field));
}

}  // namespace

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
    categoryList_ = categories;
    for (const core::Category& category : categories) {
        categories_[category.id] = {QString::fromStdString(category.name), QString::fromStdString(category.icon)};
    }
    endResetModel();
}

void EntryListModel::setView(core::EntryFilter filter, core::ListTab tab, core::SortOrder sort) {
    beginResetModel();
    filter_ = std::move(filter);
    query_ = core::search_query(filter_);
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
    categoryList_.clear();
    visible_.clear();
    rowGroup_.clear();
    headingCount_.clear();
    grouped_ = false;
    filter_ = core::EntryFilter{};
    query_ = core::SearchQuery{};
    endResetModel();
}

const core::Entry* EntryListModel::entryAt(int row) const {
    if (row < 0 || static_cast<std::size_t>(row) >= visible_.size() || visible_[static_cast<std::size_t>(row)] == kHeading) {
        return nullptr;
    }
    return &entries_[visible_[static_cast<std::size_t>(row)]];
}

int EntryListModel::rowOf(std::int64_t id) const {
    for (std::size_t row = 0; row < visible_.size(); ++row) {
        if (visible_[row] != kHeading && entries_[visible_[row]].id == id) {
            return static_cast<int>(row);
        }
    }
    return -1;
}

int EntryListModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(visible_.size());
}

Qt::ItemFlags EntryListModel::flags(const QModelIndex& index) const {
    if (index.isValid() && entryAt(index.row()) == nullptr) {
        return Qt::NoItemFlags;  // a heading
    }
    return QAbstractListModel::flags(index);
}

QVariant EntryListModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() >= static_cast<int>(visible_.size())) {
        return {};
    }
    const auto row = static_cast<std::size_t>(index.row());
    if (visible_[row] == kHeading) {
        switch (role) {
        case IsHeaderRole:
            return true;
        case HeaderTextRole:
        case Qt::AccessibleTextRole: {
            return role == HeaderTextRole ? QString(Text::tr("In %1")).arg(fieldName(rowGroup_[row]))
                                          : QString(Text::tr("Found in %1: %2")).arg(fieldName(rowGroup_[row])).arg(headingCount_[row]);
        }
        case HeaderCountRole:
            return headingCount_[row];
        default:
            return {};
        }
    }
    const core::Entry* entry = &entries_[visible_[row]];
    // Grouped: the section says where this copy of the entry was found.
    const bool inGroup = grouped_ && row < rowGroup_.size();
    const auto searchedHere = [&](core::SearchField field) {
        return inGroup ? rowGroup_[row] == field : query_.searches(field);
    };
    // Never the password: the list only shows what is safe to see at a glance.
    switch (role) {
    case Qt::DisplayRole:
    case Qt::AccessibleTextRole:
    case TitleRole:
        return QString::fromStdString(entry->title);
    case IdRole:
        return QVariant::fromValue<qlonglong>(entry->id);
    case WebsiteRole:
        return QString::fromStdString(entry->url);
    case DomainRole:
        return QString::fromStdString(secondLine(*entry).first);
    case IsHeaderRole:
        return false;
    case TitleMarksRole:
        // Only marked where it was searched (in:notes leaves the title plain).
        if (query_.words.empty() || !searchedHere(core::SearchField::Title)) {
            return QVariantList{};
        }
        return marks(entry->title, core::highlight(entry->title, query_));
    case DomainMarksRole: {
        const auto [line, field] = secondLine(*entry);
        if (query_.words.empty() || !searchedHere(field)) {
            return QVariantList{};
        }
        return marks(line, core::highlight(line, query_));
    }
    case FoundInRole: {
        if (query_.words.empty()) {
            return QString();
        }
        if (inGroup) {  // the section's field, unless the row shows it already
            const core::SearchField field = rowGroup_[row];
            const bool shown = field == core::SearchField::Title || field == secondLine(*entry).second;
            return shown ? QString() : QString(Text::tr("Found in %1")).arg(fieldName(field));
        }
        return foundInOf(*entry, core::search_entry(*entry, query_, categoryNameOf(*entry).toStdString()));
    }
    case CategoryNameRole:
    case CategoryIconRole: {
        // An item without a category gets an "Uncategorized" chip, with the sidebar's inbox icon.
        const auto it = entry->category_id ? categories_.find(*entry->category_id) : categories_.end();
        if (it == categories_.end()) {
            return role == CategoryNameRole ? Text::tr("Uncategorized") : QStringLiteral("inbox");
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
    visible_ = core::arrange(entries_, filter_, tab_, sort_, categoryList_);
    rowGroup_.clear();
    headingCount_.clear();
    grouped_ = !query_.words.empty() && !query_.fields.empty();
    if (!grouped_) {
        return;
    }
    // Sections, in the list's (ranked) order: a heading, then every entry found in that field.
    std::vector<core::RankedEntry> ranked;
    for (std::size_t index : visible_) {
        ranked.push_back({index, core::search_entry(entries_[index], query_, categoryNameOf(entries_[index]).toStdString())});
    }
    std::vector<std::size_t> rows;
    for (const core::SearchGroup& group : core::group_by_field(ranked)) {
        rows.push_back(kHeading);
        rowGroup_.push_back(group.field);
        headingCount_.push_back(static_cast<int>(group.entries.size()));
        for (const core::RankedEntry& entry : group.entries) {
            rows.push_back(entry.index);
            rowGroup_.push_back(group.field);
            headingCount_.push_back(0);
        }
    }
    visible_ = std::move(rows);
}

QString EntryListModel::secondLineOf(const core::Entry& entry) {
    return QString::fromStdString(secondLine(entry).first);
}

QString EntryListModel::foundInOf(const core::Entry& entry, const core::SearchResult& result) {
    // Every field a word was found in that the row doesn't show: "Found in description, notes".
    const core::SearchField shown = secondLine(entry).second;
    QStringList hidden;
    for (core::SearchField field : result.found_in) {
        if (field != core::SearchField::Title && field != shown) {
            hidden << fieldName(field);
        }
    }
    // Only where it was found, never the text found there (notes stay private on screen).
    return hidden.isEmpty() ? QString() : QString(Text::tr("Found in %1")).arg(hidden.join(", "));
}

QString EntryListModel::categoryNameOf(const core::Entry& entry) const {
    const auto it = entry.category_id ? categories_.find(*entry.category_id) : categories_.end();
    return it == categories_.end() ? QString() : it->second.name;
}

}  // namespace vault::ui
