#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "check.h"
#include "core/vault_stats.h"

using vault::core::count_entries;
using vault::core::overview;
using vault::core::time_ago;
using vault::core::Entry;

namespace {
Entry make(std::int64_t id, std::optional<std::int64_t> category, bool favorite) {  // synthetic
    Entry e;
    e.id = id;
    e.title = "Demo " + std::to_string(id);
    e.category_id = category;
    e.favorite = favorite;
    return e;
}
}  // namespace

int main() {
    // Empty vault.
    {
        const auto counts = count_entries({});
        CHECK(counts.all == 0);
        CHECK(counts.favorites == 0);
        CHECK(counts.per_category.empty());
        CHECK(counts.in_category(1) == 0);
    }

    const std::vector<Entry> entries = {
        make(1, 1, true),
        make(2, 1, false),
        make(3, 2, true),
        make(4, std::nullopt, true),   // no category: counts in "all" and "favorites" only
        make(5, std::nullopt, false),
    };
    const auto counts = count_entries(entries);

    CHECK(counts.all == 5);
    CHECK(counts.favorites == 3);
    CHECK(counts.in_category(1) == 2);
    CHECK(counts.in_category(2) == 1);
    CHECK(counts.in_category(99) == 0);     // unknown category
    CHECK(counts.per_category.size() == 2); // entries without a category add no key
    CHECK(counts.uncategorized == 2);

    // Overview for the welcome panel.
    {
        std::vector<Entry> entries = {make(1, 1, false), make(2, std::nullopt, false), make(3, 2, true),
                                      make(4, 1, false), make(5, 2, false)};
        entries[0].last_used_at = 500;  entries[0].updated_at = 10;
        entries[1].last_used_at = 0;    entries[1].updated_at = 40;
        entries[2].last_used_at = 900;  entries[2].updated_at = 40;  // same "updated" as #2: vault order
        entries[3].last_used_at = 700;  entries[3].updated_at = 30;
        entries[4].last_used_at = 100;  entries[4].updated_at = 20;
        entries[0].has_password = true;  entries[0].url = "https://a.example.com";
        entries[2].has_password = true;   // M16: has_password counts, the password field isn't used
        entries[0].tags = {"Work", "Streaming"};
        entries[2].tags = {"Streaming"};
        entries[3].tags = {"Streaming", "Games"};
        entries[4].tags = {"Games"};
        const auto o = overview(entries, 3, 2);
        CHECK((o.recently_used == std::vector<std::int64_t>{3, 4, 1}));     // never-used #2 is left out
        CHECK((o.recently_changed == std::vector<std::int64_t>{2, 3, 4}));
        CHECK(o.top_tags.size() == 2);                                      // the limit
        CHECK(o.top_tags[0].tag == "Streaming" && o.top_tags[0].count == 3);
        CHECK(o.top_tags[1].tag == "Games" && o.top_tags[1].count == 2);    // "Work" (1) is cut
        CHECK(o.without_password == 3);
        CHECK(o.without_website == 4);
        CHECK(o.uncategorized == 1);
        const auto none = overview({});
        CHECK(none.recently_used.empty() && none.recently_changed.empty() && none.top_tags.empty());
        CHECK(none.without_password == 0 && none.without_website == 0 && none.uncategorized == 0);
    }

    // Time in plain words.
    const std::int64_t now = 1'000'000'000;
    // L3: the parts the UI words in its language.
    using Unit = vault::core::TimeAgo::Unit;
    CHECK(vault::core::time_ago_parts(now, now).unit == Unit::JustNow);
    CHECK(vault::core::time_ago_parts(now - 5 * 60, now).unit == Unit::Minutes && vault::core::time_ago_parts(now - 5 * 60, now).count == 5);
    CHECK(vault::core::time_ago_parts(now - 30 * 60 * 60, now).unit == Unit::Yesterday);
    CHECK(vault::core::time_ago_parts(now - 3 * 24 * 60 * 60, now).count == 3);
    CHECK(vault::core::time_ago_parts(now - 800LL * 24 * 60 * 60, now).unit == Unit::Years);
    CHECK(time_ago(now, now) == "just now");
    CHECK(time_ago(now + 50, now) == "just now");  // the future
    CHECK(time_ago(now - 59, now) == "just now");
    CHECK(time_ago(now - 60, now) == "1 min ago");
    CHECK(time_ago(now - 5 * 60, now) == "5 min ago");
    CHECK(time_ago(now - 2 * 3600, now) == "2 h ago");
    CHECK(time_ago(now - 30 * 3600, now) == "yesterday");
    CHECK(time_ago(now - 3 * 86400, now) == "3 days ago");
    CHECK(time_ago(now - 40 * 86400, now) == "a month ago");
    CHECK(time_ago(now - 100 * 86400, now) == "3 months ago");
    CHECK(time_ago(now - 400 * 86400, now) == "a year ago");
    CHECK(time_ago(now - 800 * 86400, now) == "2 years ago");

    return vault::test::result();
}
