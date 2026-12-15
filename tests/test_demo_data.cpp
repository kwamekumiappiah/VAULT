#include <cstdint>
#include <set>

#include "check.h"
#include "core/demo_data.h"

int main() {
    const auto categories = vault::core::demo_categories();
    const auto entries = vault::core::demo_entries();

    CHECK(categories.size() == 3);
    CHECK(!entries.empty());

    std::set<std::int64_t> category_ids;
    for (const auto& c : categories) {
        CHECK(!c.name.empty());
        CHECK(category_ids.insert(c.id).second);       // category IDs are unique
    }

    std::set<std::int64_t> entry_ids;
    for (const auto& e : entries) {
        CHECK(entry_ids.insert(e.id).second);          // entry IDs are unique
        CHECK(!e.title.empty());
        CHECK(!e.password.empty());
        if (e.category_id) {
            CHECK(category_ids.count(*e.category_id) == 1);  // points at a real category
        }
    }
    return vault::test::result();
}
