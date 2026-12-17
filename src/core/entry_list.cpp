#include "core/entry_list.h"

#include <algorithm>
#include <cctype>
#include <map>

#include "core/search.h"

namespace vault::core {

namespace {

bool in_tab(const Entry& entry, ListTab tab) {
    switch (tab) {
    case ListTab::All:
        return true;
    case ListTab::Favorites:
        return entry.favorite;
    case ListTab::Recent:
        return entry.last_used_at > 0;
    }
    return true;
}

// A < B ignoring case (ASCII letters only, like the search).
bool less_ignore_case(const std::string& a, const std::string& b) {
    return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end(), [](char x, char y) {
        return std::tolower(static_cast<unsigned char>(x)) < std::tolower(static_cast<unsigned char>(y));
    });
}

bool same_ignore_case(const std::string& a, const std::string& b) {
    return !less_ignore_case(a, b) && !less_ignore_case(b, a);
}

std::string category_name(const std::vector<Category>& categories, const Entry& entry) {
    if (entry.category_id) {
        for (const Category& category : categories) {
            if (category.id == *entry.category_id) {
                return category.name;
            }
        }
    }
    return {};
}

}  // namespace

std::vector<std::size_t> arrange(const std::vector<Entry>& entries, const EntryFilter& filter, ListTab tab,
                                 SortOrder sort, const std::vector<Category>& categories) {
    // The search is read once; every other part of the filter is checked as before.
    const SearchQuery query = search_query(filter);
    EntryFilter rest = filter;
    rest.query.clear();
    rest.search_fields.clear();
    std::vector<std::size_t> rows;
    std::map<std::size_t, int> score;    // row -> search score (lower = better)
    std::map<std::size_t, int> hitCount;  // row -> how many things it matched (more = better)
    for (std::size_t i = 0; i < entries.size(); ++i) {
        if (!matches(entries[i], rest) || !in_tab(entries[i], tab)) {
            continue;
        }
        if (!query.empty()) {
            const SearchResult result = search_entry(entries[i], query, category_name(categories, entries[i]));
            if (!result.matched) {
                continue;
            }
            score[i] = result.score;
            hitCount[i] = result.matches;
        }
        rows.push_back(i);
    }
    // "a comes before b"; ties are broken by id so the order never jumps around.
    auto before = [&entries, tab, sort](std::size_t ia, std::size_t ib) {
        const Entry& a = entries[ia];
        const Entry& b = entries[ib];
        if (tab == ListTab::Recent) {
            if (a.last_used_at != b.last_used_at) {
                return a.last_used_at > b.last_used_at;
            }
            return a.id < b.id;
        }
        switch (sort) {
        case SortOrder::Custom:
            return ia < ib;  // the entries' own order
        case SortOrder::NameAscending:
            if (!same_ignore_case(a.title, b.title)) {
                return less_ignore_case(a.title, b.title);
            }
            break;
        case SortOrder::NameDescending:
            if (!same_ignore_case(a.title, b.title)) {
                return less_ignore_case(b.title, a.title);
            }
            break;
        case SortOrder::RecentlyUpdated:
            if (a.updated_at != b.updated_at) {
                return a.updated_at > b.updated_at;
            }
            break;
        case SortOrder::RecentlyAdded:
            if (a.created_at != b.created_at) {
                return a.created_at > b.created_at;
            }
            break;
        }
        return a.id < b.id;
    };
    std::sort(rows.begin(), rows.end(), before);
    if (!query.empty()) {  // the most matches first, then the best ones; equal ones keep the order above
        std::stable_sort(rows.begin(), rows.end(), [&score, &hitCount](std::size_t a, std::size_t b) {
            if (hitCount[a] != hitCount[b]) {
                return hitCount[a] > hitCount[b];
            }
            return score[a] < score[b];
        });
    }
    return rows;
}

TabCounts count_tabs(const std::vector<Entry>& entries, const EntryFilter& filter,
                     const std::vector<Category>& categories) {
    const SearchQuery query = search_query(filter);
    EntryFilter rest = filter;
    rest.query.clear();
    rest.search_fields.clear();
    TabCounts counts;
    for (const Entry& entry : entries) {
        if (!matches(entry, rest) ||
            (!query.empty() && !search_entry(entry, query, category_name(categories, entry)).matched)) {
            continue;
        }
        ++counts.all;
        counts.favorites += entry.favorite ? 1 : 0;
        counts.recent += entry.last_used_at > 0 ? 1 : 0;
    }
    return counts;
}

std::vector<std::string> all_tags(const std::vector<Entry>& entries) {
    std::vector<std::string> tags;
    for (const Entry& entry : entries) {
        for (const std::string& tag : entry.tags) {
            if (std::find(tags.begin(), tags.end(), tag) == tags.end()) {
                tags.push_back(tag);
            }
        }
    }
    std::sort(tags.begin(), tags.end(), [](const std::string& a, const std::string& b) {
        return !same_ignore_case(a, b) ? less_ignore_case(a, b) : a < b;
    });
    return tags;
}

bool toggle_favorite(std::vector<Entry>& entries, std::int64_t id) {
    for (Entry& entry : entries) {
        if (entry.id == id) {
            entry.favorite = !entry.favorite;
            return true;
        }
    }
    return false;
}

bool mark_used(std::vector<Entry>& entries, std::int64_t id, std::int64_t now) {
    for (Entry& entry : entries) {
        if (entry.id == id) {
            entry.last_used_at = now;
            return true;
        }
    }
    return false;
}

void adopt_order(std::vector<Entry>& entries, SortOrder sort) {
    if (sort == SortOrder::Custom) {
        return;
    }
    const std::vector<std::size_t> order = arrange(entries, EntryFilter{}, ListTab::All, sort);
    std::vector<Entry> sorted;
    sorted.reserve(entries.size());
    for (const std::size_t i : order) {
        sorted.push_back(std::move(entries[i]));
    }
    entries = std::move(sorted);
}

bool move_entry(std::vector<Entry>& entries, std::int64_t id, std::int64_t neighbour_id, bool after) {
    if (id == neighbour_id) {
        return false;
    }
    auto byId = [&entries](std::int64_t wanted) {
        return std::find_if(entries.begin(), entries.end(), [wanted](const Entry& e) { return e.id == wanted; });
    };
    auto moving = byId(id);
    if (moving == entries.end() || byId(neighbour_id) == entries.end()) {
        return false;
    }
    Entry entry = std::move(*moving);
    entries.erase(moving);
    auto neighbour = byId(neighbour_id);  // found again: erasing moved the ones after it
    entries.insert(after ? neighbour + 1 : neighbour, std::move(entry));
    return true;
}

std::size_t monogram_colour(const std::string& title, std::size_t colours) {
    // FNV-1a: a simple, well-spread hash. (Not for security; just to pick a colour.)
    std::uint32_t hash = 2166136261U;
    for (const char c : title) {
        hash ^= static_cast<std::uint32_t>(std::tolower(static_cast<unsigned char>(c)));
        hash *= 16777619U;
    }
    return hash % colours;
}

}  // namespace vault::core
