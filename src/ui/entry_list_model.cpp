#include "ui/entry_list_model.h"

#include <QPoint>
#include <QVariantList>
#include <utility>

#include "core/url.h"

namespace vault::ui {

namespace {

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
    switch (field) {
    case core::SearchField::Title:    return "title";
    case core::SearchField::Subtitle: return "description";
    case core::SearchField::Website:  return "website";
    case core::SearchField::Username: return "username";
    case core::SearchField::Tags:     return "tags";
    case core::SearchField::Category: return "category";
    case core::SearchField::Notes:    return "notes";
    }
    return {};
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
    query_ = core::parse_search(filter_.query);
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
    filter_ = core::EntryFilter{};
    query_ = core::SearchQuery{};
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
    case DomainRole:
        return QString::fromStdString(secondLine(*entry).first);
    case TitleMarksRole:
        return query_.words.empty() ? QVariantList{} : marks(entry->title, core::highlight(entry->title, query_));
    case DomainMarksRole: {
        if (query_.words.empty()) {
            return QVariantList{};
        }
        const std::string line = secondLine(*entry).first;
        return marks(line, core::highlight(line, query_));
    }
    case FoundInRole:
        if (query_.words.empty()) {
            return QString();
        }
        return foundInOf(*entry, core::search_entry(*entry, query_, categoryNameOf(*entry).toStdString()));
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
    visible_ = core::arrange(entries_, filter_, tab_, sort_, categoryList_);
}

QString EntryListModel::secondLineOf(const core::Entry& entry) {
    return QString::fromStdString(secondLine(entry).first);
}

QString EntryListModel::foundInOf(const core::Entry& entry, const core::SearchResult& result) {
    // The most important field a word was found in that the row doesn't show.
    const core::SearchField shown = secondLine(entry).second;
    bool any = false;
    core::SearchField hidden = core::SearchField::Notes;
    for (const core::SearchHit& hit : result.hits) {
        if (hit.field != core::SearchField::Title && hit.field != shown && (!any || hit.field < hidden)) {
            hidden = hit.field;
            any = true;
        }
    }
    // Only where it was found, never the text found there (notes stay private on screen).
    return any ? QString("Found in %1").arg(fieldName(hidden)) : QString();
}

QString EntryListModel::categoryNameOf(const core::Entry& entry) const {
    const auto it = entry.category_id ? categories_.find(*entry.category_id) : categories_.end();
    return it == categories_.end() ? QString() : it->second.name;
}

}  // namespace vault::ui
