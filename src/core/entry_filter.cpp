#include "core/entry_filter.h"

#include <algorithm>

#include "core/search.h"

namespace vault::core {

SearchQuery search_query(const EntryFilter& filter) {
    SearchQuery query = parse_search(filter.query);
    query.now = filter.now;
    query.password_flags = filter.password_flags;
    for (SearchField field : filter.search_fields) {
        if (std::find(query.fields.begin(), query.fields.end(), field) == query.fields.end()) {
            query.fields.push_back(field);
        }
    }
    return query;
}


bool matches(const Entry& entry, const EntryFilter& filter, const std::string& category_name) {
    if (filter.favorites_only && !entry.favorite) {
        return false;
    }
    if (filter.uncategorized_only && entry.category_id) {
        return false;
    }
    if (filter.without_password && entry.has_password) {
        return false;
    }
    if (filter.without_website && !entry.url.empty()) {
        return false;
    }
    if (filter.category_id && entry.category_id != filter.category_id) {
        return false;
    }
    if (!filter.tags.empty()) {
        const bool tagged = std::any_of(filter.tags.begin(), filter.tags.end(), [&entry](const std::string& tag) {
            return std::find(entry.tags.begin(), entry.tags.end(), tag) != entry.tags.end();
        });
        if (!tagged) {
            return false;
        }
    }
    if (filter.query.empty()) {
        return true;
    }
    return search_entry(entry, search_query(filter), category_name).matched;
}

}  // namespace vault::core
