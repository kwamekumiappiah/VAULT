#include <set>
#include <string>
#include <vector>

#include "check.h"
#include "core/entry_list.h"

using namespace vault::core;

namespace {
// Synthetic test data only.
Entry make(std::int64_t id, std::string title, std::int64_t created, std::int64_t updated, bool favorite = false,
           std::vector<std::string> tags = {}) {
    Entry e;
    e.id = id;
    e.title = std::move(title);
    e.username = "demo_user";
    e.password = "synthetic-Secret-" + std::to_string(id);
    e.url = "https://example.com";
    e.created_at = created;
    e.updated_at = updated;
    e.favorite = favorite;
    e.tags = std::move(tags);
    return e;
}

std::vector<std::int64_t> ids(const std::vector<Entry>& entries, const std::vector<std::size_t>& rows) {
    std::vector<std::int64_t> out;
    for (std::size_t row : rows) {
        out.push_back(entries[row].id);
    }
    return out;
}

using Ids = std::vector<std::int64_t>;
}  // namespace

int main() {
    std::vector<Entry> entries = {
        make(1, "beta Mail", 100, 500, true, {"Work"}),
        make(2, "Alpha Bank", 300, 300, false, {"Money", "work"}),
        make(3, "gamma Games", 200, 900, true),
        make(4, "Alpha Bank", 400, 400),  // same title as 2: tie broken by id
    };
    const EntryFilter all{};

    // Sorting.
    CHECK(ids(entries, arrange(entries, all, ListTab::All, SortOrder::NameAscending)) == (Ids{2, 4, 1, 3}));
    CHECK(ids(entries, arrange(entries, all, ListTab::All, SortOrder::NameDescending)) == (Ids{3, 1, 2, 4}));
    CHECK(ids(entries, arrange(entries, all, ListTab::All, SortOrder::RecentlyUpdated)) == (Ids{3, 1, 4, 2}));
    CHECK(ids(entries, arrange(entries, all, ListTab::All, SortOrder::RecentlyAdded)) == (Ids{4, 2, 3, 1}));

    // Tabs.
    CHECK(ids(entries, arrange(entries, all, ListTab::Favorites, SortOrder::NameAscending)) == (Ids{1, 3}));
    CHECK(arrange(entries, all, ListTab::Recent, SortOrder::NameAscending).empty());  // nothing used yet

    // Recent: used entries only, most recent first, whatever the sort.
    CHECK(mark_used(entries, 2, 1000));
    CHECK(mark_used(entries, 3, 2000));
    CHECK(!mark_used(entries, 99, 3000));  // no such entry
    CHECK(ids(entries, arrange(entries, all, ListTab::Recent, SortOrder::NameAscending)) == (Ids{3, 2}));
    CHECK(ids(entries, arrange(entries, all, ListTab::Recent, SortOrder::NameDescending)) == (Ids{3, 2}));
    CHECK(mark_used(entries, 2, 3000));  // used again: moves to the top
    CHECK(ids(entries, arrange(entries, all, ListTab::Recent, SortOrder::RecentlyAdded)) == (Ids{2, 3}));

    // The tab works together with the filter (search, tags, ...).
    EntryFilter search;
    search.query = "alpha";
    CHECK(ids(entries, arrange(entries, search, ListTab::All, SortOrder::NameAscending)) == (Ids{2, 4}));
    CHECK(ids(entries, arrange(entries, search, ListTab::Recent, SortOrder::NameAscending)) == (Ids{2}));

    // Counts per tab follow the filter.
    const TabCounts counts = count_tabs(entries, all);
    CHECK(counts.all == 4 && counts.favorites == 2 && counts.recent == 2);
    const TabCounts searched = count_tabs(entries, search);
    CHECK(searched.all == 2 && searched.favorites == 0 && searched.recent == 1);

    // Tag filter: any of the chosen tags; tags are matched exactly (case matters).
    EntryFilter work;
    work.tags = {"Work"};
    CHECK(ids(entries, arrange(entries, work, ListTab::All, SortOrder::NameAscending)) == (Ids{1}));
    work.tags = {"Work", "Money"};
    CHECK(ids(entries, arrange(entries, work, ListTab::All, SortOrder::NameAscending)) == (Ids{2, 1}));

    // All tags, once each, A to Z ignoring case.
    CHECK(all_tags(entries) == (std::vector<std::string>{"Money", "Work", "work"}));
    CHECK(all_tags({}).empty());

    // Favourites.
    CHECK(toggle_favorite(entries, 2));
    CHECK(entries[1].favorite);
    CHECK(entries[1].updated_at == 300);  // not counted as an edit
    CHECK(toggle_favorite(entries, 2));
    CHECK(!entries[1].favorite);
    CHECK(!toggle_favorite(entries, 99));

    // "My order": the entries' own order, and moving entries within it.
    std::vector<Entry> mine = {make(1, "c", 3, 3), make(2, "a", 1, 1), make(3, "d", 4, 4), make(4, "b", 2, 2)};
    CHECK(ids(mine, arrange(mine, all, ListTab::All, SortOrder::Custom)) == (Ids{1, 2, 3, 4}));
    adopt_order(mine, SortOrder::NameAscending);  // what you see becomes your order
    CHECK(ids(mine, arrange(mine, all, ListTab::All, SortOrder::Custom)) == (Ids{2, 4, 1, 3}));
    adopt_order(mine, SortOrder::Custom);         // no change
    CHECK(ids(mine, arrange(mine, all, ListTab::All, SortOrder::Custom)) == (Ids{2, 4, 1, 3}));
    CHECK(move_entry(mine, 3, 2, false));         // to the top: before the first
    CHECK(ids(mine, arrange(mine, all, ListTab::All, SortOrder::Custom)) == (Ids{3, 2, 4, 1}));
    CHECK(move_entry(mine, 3, 1, true));          // to the bottom: after the last
    CHECK(ids(mine, arrange(mine, all, ListTab::All, SortOrder::Custom)) == (Ids{2, 4, 1, 3}));
    CHECK(move_entry(mine, 2, 4, true));          // down one
    CHECK(ids(mine, arrange(mine, all, ListTab::All, SortOrder::Custom)) == (Ids{4, 2, 1, 3}));
    CHECK(move_entry(mine, 1, 2, false));         // up one
    CHECK(ids(mine, arrange(mine, all, ListTab::All, SortOrder::Custom)) == (Ids{4, 1, 2, 3}));
    CHECK(!move_entry(mine, 1, 1, false));        // onto itself
    CHECK(!move_entry(mine, 99, 1, false));       // unknown entry
    CHECK(!move_entry(mine, 1, 99, true));        // unknown neighbour
    CHECK(ids(mine, arrange(mine, all, ListTab::All, SortOrder::Custom)) == (Ids{4, 1, 2, 3}));  // unchanged
    CHECK(mine.size() == 4 && mine[1].password == "synthetic-Secret-1");  // nothing lost or mixed up
    // Moving within a filtered view: the entry lands next to its visible neighbour.
    mine[0].favorite = true;  // 4
    mine[3].favorite = true;  // 3
    CHECK(ids(mine, arrange(mine, all, ListTab::Favorites, SortOrder::Custom)) == (Ids{4, 3}));
    CHECK(move_entry(mine, 3, 4, false));
    CHECK(ids(mine, arrange(mine, all, ListTab::Favorites, SortOrder::Custom)) == (Ids{3, 4}));
    CHECK(ids(mine, arrange(mine, all, ListTab::All, SortOrder::Custom)) == (Ids{3, 4, 1, 2}));

    // Monogram colours: stable, in range, ignore case, and spread out.
    CHECK(monogram_colour("Example Mail", 8) == monogram_colour("Example Mail", 8));
    CHECK(monogram_colour("Example Mail", 8) == monogram_colour("example mail", 8));
    CHECK(monogram_colour("", 8) < 8);
    std::set<std::size_t> used;
    for (const char* title : {"Mail", "Bank", "Games", "Music", "Photos", "Shop", "Travel", "Work", "Cloud", "Forum"}) {
        const std::size_t colour = monogram_colour(title, 8);
        CHECK(colour < 8);
        used.insert(colour);
    }
    CHECK(used.size() >= 4);  // ten titles don't all land on one or two colours

    return vault::test::result();
}
