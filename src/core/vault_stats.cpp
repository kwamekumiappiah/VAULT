#include "core/vault_stats.h"

#include <algorithm>

namespace vault::core {

std::size_t VaultCounts::in_category(std::int64_t category_id) const {
    const auto it = per_category.find(category_id);
    return it == per_category.end() ? 0 : it->second;
}

VaultCounts count_entries(const std::vector<Entry>& entries) {
    VaultCounts counts;
    counts.all = entries.size();
    for (const Entry& entry : entries) {
        if (entry.favorite) {
            ++counts.favorites;
        }
        if (entry.category_id) {
            ++counts.per_category[*entry.category_id];
        } else {
            ++counts.uncategorized;
        }
    }
    return counts;
}

namespace {

// Up to `limit` ids of the entries with the largest `time` (> 0 only if `usedOnly`), largest first.
template <typename TimeOf>
std::vector<std::int64_t> newest(const std::vector<Entry>& entries, std::size_t limit, bool usedOnly, TimeOf time) {
    std::vector<const Entry*> picked;
    for (const Entry& entry : entries) {
        if (!usedOnly || time(entry) > 0) {
            picked.push_back(&entry);
        }
    }
    std::stable_sort(picked.begin(), picked.end(), [&time](const Entry* a, const Entry* b) { return time(*a) > time(*b); });
    std::vector<std::int64_t> ids;
    for (std::size_t i = 0; i < picked.size() && i < limit; ++i) {
        ids.push_back(picked[i]->id);
    }
    return ids;
}

std::string plural(std::int64_t n, const char* one, const char* many) {
    return n == 1 ? std::string(one) : std::to_string(n) + " " + many;
}

}  // namespace

VaultOverview overview(const std::vector<Entry>& entries, std::size_t recent_limit, std::size_t tag_limit) {
    VaultOverview result;
    result.recently_used = newest(entries, recent_limit, true, [](const Entry& e) { return e.last_used_at; });
    result.recently_changed = newest(entries, recent_limit, false, [](const Entry& e) { return e.updated_at; });
    for (const Entry& entry : entries) {
        result.without_password += entry.has_password ? 0 : 1;
        result.without_website += entry.url.empty() ? 1 : 0;
        result.uncategorized += entry.category_id ? 0 : 1;
        for (const std::string& tag : entry.tags) {  // the same spelling = the same tag (as the tag filter)
            auto it = std::find_if(result.top_tags.begin(), result.top_tags.end(),
                                   [&tag](const TagCount& known) { return known.tag == tag; });
            if (it == result.top_tags.end()) {
                result.top_tags.push_back({tag, 1});
            } else {
                ++it->count;
            }
        }
    }
    std::sort(result.top_tags.begin(), result.top_tags.end(), [](const TagCount& a, const TagCount& b) {
        return a.count != b.count ? a.count > b.count : a.tag < b.tag;
    });
    if (result.top_tags.size() > tag_limit) {
        result.top_tags.resize(tag_limit);
    }
    return result;
}

TimeAgo time_ago_parts(std::int64_t then, std::int64_t now) {
    using Unit = TimeAgo::Unit;
    const std::int64_t seconds = now - then;
    constexpr std::int64_t kMinute = 60;
    constexpr std::int64_t kHour = 60 * kMinute;
    constexpr std::int64_t kDay = 24 * kHour;
    if (seconds < kMinute) {
        return {Unit::JustNow, 0};
    }
    if (seconds < kHour) {
        return {Unit::Minutes, seconds / kMinute};
    }
    if (seconds < kDay) {
        return {Unit::Hours, seconds / kHour};
    }
    if (seconds < 2 * kDay) {
        return {Unit::Yesterday, 0};
    }
    if (seconds < 30 * kDay) {
        return {Unit::Days, seconds / kDay};
    }
    if (seconds < 365 * kDay) {
        return {Unit::Months, seconds / (30 * kDay)};
    }
    return {Unit::Years, seconds / (365 * kDay)};
}

std::string time_ago(std::int64_t then, std::int64_t now) {
    using Unit = TimeAgo::Unit;
    const TimeAgo ago = time_ago_parts(then, now);
    switch (ago.unit) {
        case Unit::JustNow: return "just now";
        case Unit::Minutes: return std::to_string(ago.count) + " min ago";
        case Unit::Hours: return std::to_string(ago.count) + " h ago";
        case Unit::Yesterday: return "yesterday";
        case Unit::Days: return std::to_string(ago.count) + " days ago";
        case Unit::Months: return plural(ago.count, "a month", "months") + " ago";
        case Unit::Years: return plural(ago.count, "a year", "years") + " ago";
    }
    return {};
}

}  // namespace vault::core
