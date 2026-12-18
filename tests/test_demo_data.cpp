#include <cstdint>
#include <set>
#include <string>

#include "check.h"
#include "core/demo_data.h"
#include "core/url.h"
#include "core/vault_stats.h"

namespace {

bool ends_with(const std::string& text, const std::string& suffix) {
    return text.size() >= suffix.size()
        && text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

// Demo data may only point at domains reserved for documentation (RFC 2606 / RFC 5737),
// so it can never be a real site.
bool is_reserved_demo_host(const std::string& host) {
    for (const char* domain : {"example.com", "example.org", "example.net"}) {
        if (host == domain || ends_with(host, std::string(".") + domain)) {
            return true;
        }
    }
    return host.rfind("192.0.2.", 0) == 0;
}

}  // namespace

int main() {
    const auto categories = vault::core::demo_categories();
    const auto entries = vault::core::demo_entries();

    CHECK(categories.size() == 5);
    CHECK(entries.size() == 28);

    std::set<std::int64_t> category_ids;
    for (const auto& c : categories) {
        CHECK(!c.name.empty());
        CHECK(!c.icon.empty());
        CHECK(category_ids.insert(c.id).second);       // category IDs are unique
    }

    std::set<std::int64_t> entry_ids;
    for (const auto& e : entries) {
        CHECK(entry_ids.insert(e.id).second);          // entry IDs are unique
        CHECK(!e.title.empty());
        CHECK(e.has_password);
        CHECK(e.has_password);                         // M16: the list only looks at this
        CHECK(e.updated_at >= e.created_at);
        CHECK(is_reserved_demo_host(vault::core::display_domain(e.url)));
        if (e.category_id) {
            CHECK(category_ids.count(*e.category_id) == 1);  // points at a real category
        }
    }

    // The numbers the sidebar shows, matching the design (12 + 4 + 3 + 2 + 7 = 28).
    const auto counts = vault::core::count_entries(entries);
    CHECK(counts.all == 28);
    CHECK(counts.favorites == 5);
    CHECK(counts.in_category(1) == 12);
    CHECK(counts.in_category(2) == 4);
    CHECK(counts.in_category(3) == 3);
    CHECK(counts.in_category(4) == 2);
    CHECK(counts.in_category(5) == 7);

    return vault::test::result();
}
