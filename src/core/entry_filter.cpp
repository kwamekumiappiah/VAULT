#include "core/entry_filter.h"

#include <algorithm>
#include <cctype>

namespace vault::core {

namespace {

char to_lower(char c) {
    return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
}

bool contains_ignore_case(const std::string& text, const std::string& needle) {
    const auto it = std::search(text.begin(), text.end(), needle.begin(), needle.end(),
                                [](char a, char b) { return to_lower(a) == to_lower(b); });
    return it != text.end();
}

}  // namespace

bool matches(const Entry& entry, const EntryFilter& filter) {
    if (filter.favorites_only && !entry.favorite) {
        return false;
    }
    if (filter.uncategorized_only && entry.category_id) {
        return false;
    }
    if (filter.without_password && !entry.password.empty()) {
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
    return contains_ignore_case(entry.title, filter.query)
        || contains_ignore_case(entry.username, filter.query)
        || contains_ignore_case(entry.url, filter.query);
}

}  // namespace vault::core
