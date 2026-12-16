#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <vector>

#include "core/entry.h"

namespace vault::core {

// Numbers shown next to the sidebar items.
struct VaultCounts {
    std::size_t all = 0;
    std::size_t favorites = 0;
    std::size_t uncategorized = 0;                     // entries without a category
    std::map<std::int64_t, std::size_t> per_category;  // category id -> entries in it

    // Entries in this category (0 if it has none).
    [[nodiscard]] std::size_t in_category(std::int64_t category_id) const;
};

// Counts the entries. Entries without a category count in `all` and `uncategorized`.
[[nodiscard]] VaultCounts count_entries(const std::vector<Entry>& entries);

}  // namespace vault::core
