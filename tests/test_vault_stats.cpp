#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "check.h"
#include "core/vault_stats.h"

using vault::core::count_entries;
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

    return vault::test::result();
}
