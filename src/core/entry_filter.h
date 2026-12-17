#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/entry.h"

namespace vault::core {

struct EntryFilter {
    std::optional<std::int64_t> category_id;  // empty = any category
    std::string query;                        // empty = no search
    bool favorites_only = false;              // true = only entries marked favorite
    bool uncategorized_only = false;          // true = only entries without a category
    bool without_password = false;            // true = only entries with no password stored
    bool without_website = false;             // true = only entries with no website
    std::vector<std::string> tags;            // empty = any; else the entry has at least one of them
};

// True if the entry should be listed for this filter. All set parts must match.
// Search is case-insensitive (ASCII letters only for now) and looks at the
// title, username and URL. It never looks at the password or the notes.
[[nodiscard]] bool matches(const Entry& entry, const EntryFilter& filter);

}  // namespace vault::core
