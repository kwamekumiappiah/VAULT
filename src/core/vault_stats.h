#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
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

// A tag and how many entries have it.
struct TagCount {
    std::string tag;
    std::size_t count = 0;
};

// What the detail card shows while no item is chosen. Real numbers only.
struct VaultOverview {
    std::vector<std::int64_t> recently_used;     // ids, last used first; only entries used at least once
    std::vector<std::int64_t> recently_changed;  // ids, last added or edited first
    std::vector<TagCount> top_tags;              // most used first; equal counts in A to Z order
    std::size_t without_password = 0;
    std::size_t without_website = 0;
    std::size_t uncategorized = 0;
};

// The overview, with at most `recent_limit` entries in each recent list and `tag_limit` tags.
// Equal times keep the entries' order in the vault.
[[nodiscard]] VaultOverview overview(const std::vector<Entry>& entries, std::size_t recent_limit = 3,
                                     std::size_t tag_limit = 6);

// How long ago `then` was, seen at `now` (both seconds since 1970), as a unit and a number,
// for the UI to word in its language (L3): JustNow, 5 Minutes, 2 Hours, Yesterday, 3 Days,
// 1 Month, 2 Years. A time in the future (a clock changed) counts as JustNow.
struct TimeAgo {
    enum class Unit { JustNow, Minutes, Hours, Yesterday, Days, Months, Years };
    Unit unit = Unit::JustNow;
    std::int64_t count = 0;  // 0 for JustNow and Yesterday
};
[[nodiscard]] TimeAgo time_ago_parts(std::int64_t then, std::int64_t now);

// The same in English words: "just now", "5 min ago", "2 h ago", "yesterday", "3 days ago",
// "a month ago", "2 years ago" (the UI uses its own words: ui/text.h's timeAgo).
[[nodiscard]] std::string time_ago(std::int64_t then, std::int64_t now);

}  // namespace vault::core
