#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/entry.h"
#include "core/search.h"

namespace vault::core {

struct EntryFilter {
    std::optional<std::int64_t> category_id;  // empty = any category
    std::string query;                        // empty = no search
    bool favorites_only = false;              // true = only entries marked favorite
    bool uncategorized_only = false;          // true = only entries without a category
    bool without_password = false;            // true = only entries with no password stored
    bool without_website = false;             // true = only entries with no website
    std::vector<std::string> tags;            // empty = any; else the entry has at least one of them
    std::vector<SearchField> search_fields;   // where `query` looks (the field chips); empty = everywhere
    std::int64_t now = 0;                     // Unix time for updated: and is:old (0 = updated: is ignored)
    // R5: what the password check found, for is:weak / is:fair / is:reused (null = nothing yet).
    std::shared_ptr<const PasswordFlags> password_flags;
};

// The search to run for this filter: `query` read by parse_search, plus `search_fields`
// (added to any in: typed in the query), `now` and `password_flags`.
[[nodiscard]] SearchQuery search_query(const EntryFilter& filter);

// True if the entry should be listed for this filter. All set parts must match.
// `query` is searched with core::search (see search.h and docs/search-design.md): title,
// description, website, username, tags, category name and notes, ignoring capitals and
// accents, with typed filters such as tag:work. It never looks at the password.
// `category_name` is the name of the entry's category ("" if none), for searching by it.
[[nodiscard]] bool matches(const Entry& entry, const EntryFilter& filter, const std::string& category_name = "");

}  // namespace vault::core
