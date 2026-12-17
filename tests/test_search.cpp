#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "check.h"
#include "core/entry_list.h"
#include "core/search.h"

using vault::core::Category;
using vault::core::Entry;
using vault::core::fold;
using vault::core::highlight;
using vault::core::MatchKind;
using vault::core::parse_search;
using vault::core::search_entries;
using vault::core::search_entry;
using vault::core::SearchField;

namespace {

Entry make(std::int64_t id, const std::string& title) {  // synthetic test data only
    Entry e;
    e.id = id;
    e.title = title;
    e.password = "synthetic-Secret-42";
    return e;
}

bool found(const Entry& entry, const std::string& query, const std::string& category = "") {
    return search_entry(entry, parse_search(query), category).matched;
}

std::vector<std::int64_t> ids(const std::vector<Entry>& entries, const std::vector<Category>& categories,
                              const std::string& query) {
    std::vector<std::int64_t> out;
    for (const auto& ranked : search_entries(entries, categories, parse_search(query))) {
        out.push_back(entries[ranked.index].id);
    }
    return out;
}

}  // namespace

int main() {
    // --- Folding: capitals and accents ---
    CHECK(fold("Caf\xC3\xA9") == U"cafe");                 // Café
    CHECK(fold("\xC3\x85SE \xC5\x81\xC3\xB3" "d\xC5\xBA") == U"ase lodz");  // ÅSE Łódź
    CHECK(fold("GitHub") == U"github");
    CHECK(fold("\xD0\x96") == U"\x0436");                  // Ж -> ж

    // --- Parsing ---
    {
        const auto q = parse_search("  tag:Work  git   is:fav no:password cat:fin site:example foo:bar ");
        CHECK(q.words == (std::vector<std::u32string>{U"git", U"foo:bar"}));  // unknown prefix = text
        CHECK(q.tags == (std::vector<std::u32string>{U"work"}));
        CHECK(q.categories == (std::vector<std::u32string>{U"fin"}));
        CHECK(q.sites == (std::vector<std::u32string>{U"example"}));
        CHECK(q.favorites_only && q.without_password && !q.without_website && !q.without_category);
        CHECK(parse_search("").empty());
        CHECK(parse_search("   ").empty());
        CHECK(!parse_search("no:website").empty());
        CHECK(parse_search("tag:").words == (std::vector<std::u32string>{U"tag:"}));  // no value: plain text
    }

    // --- Kinds of match in the title ---
    {
        Entry e = make(1, "Demo Bank");
        CHECK(found(e, "demo"));
        CHECK(found(e, "bank"));                 // a later word
        CHECK(found(e, "db"));                   // initials
        CHECK(found(e, "mo b"));                 // "mo" inside, "b" a word start
        CHECK(found(e, "BANK"));                 // capitals ignored
        CHECK(!found(e, "x"));
        CHECK(!found(e, "e"));                   // one letter only counts at a word start
        CHECK(found(e, "b"));
        CHECK(found(e, "dmeo"));                 // swapped letters: one typo
        CHECK(!found(e, "dme"));                 // 3 letters: no typos allowed
        CHECK(!found(e, "bnk demo"));           // "bnk": 3 letters, no typo allowed
    }
    {
        Entry e = make(1, "GitHub");
        const auto r = search_entry(e, parse_search("hub"), "");
        CHECK(r.matched);                        // a capital inside starts a word
        CHECK(found(e, "gh"));                   // initials of Git+Hub
        CHECK(found(e, "githb"));                // a typo
        CHECK(!found(e, "netflix"));
    }
    {
        Entry e = make(1, "Netflix");
        CHECK(found(e, "netflx"));               // one letter missing
        CHECK(found(e, "nteflix"));              // two swapped
        CHECK(found(e, "netfl"));                // still typing
        CHECK(!found(e, "nxtfxx"));              // too far
        Entry cafe = make(2, "Caf\xC3\xA9 Corner");
        CHECK(found(cafe, "cafe"));              // accents ignored
        CHECK(found(cafe, "CAF\xC3\x89"));       // CAFÉ
    }

    // --- Fields and their order ---
    {
        Entry e = make(1, "Mail");
        e.subtitle = "Family account";
        e.url = "https://post.example.com";
        e.username = "demo_user";
        e.notes = "router code in the drawer";
        e.tags = {"Streaming"};
        CHECK(search_entry(e, parse_search("mail"), "").best_field() == SearchField::Title);
        CHECK(search_entry(e, parse_search("family"), "").best_field() == SearchField::Subtitle);
        CHECK(search_entry(e, parse_search("post"), "").best_field() == SearchField::Website);
        CHECK(search_entry(e, parse_search("demo_user"), "").best_field() == SearchField::Username);
        CHECK(search_entry(e, parse_search("stream"), "").best_field() == SearchField::Tags);
        CHECK(search_entry(e, parse_search("personal"), "Personal").best_field() == SearchField::Category);
        CHECK(search_entry(e, parse_search("drawer"), "").best_field() == SearchField::Notes);
        CHECK(!found(e, "synthetic"));           // the password is never searched
        CHECK(!found(e, "Secret-42"));
        // Two words in two fields: both must be somewhere.
        CHECK(found(e, "mail drawer"));
        CHECK(!found(e, "mail zebra"));
    }

    // --- Highlight ranges are bytes of the original text ---
    {
        Entry e = make(1, "Caf\xC3\xA9 Bank");  // "Café Bank": é is 2 bytes
        const auto r = search_entry(e, parse_search("bank"), "");
        const auto* hit = r.hit(SearchField::Title);
        CHECK(hit != nullptr);
        CHECK(hit != nullptr && hit->ranges.size() == 1 && hit->ranges[0].first == 6 && hit->ranges[0].second == 10);
        const auto r2 = search_entry(e, parse_search("cafe"), "");
        const auto* hit2 = r2.hit(SearchField::Title);
        CHECK(hit2 != nullptr && hit2->ranges[0].first == 0 && hit2->ranges[0].second == 5);  // includes both bytes of é
        Entry gh = make(2, "GitHub");
        const auto* initials = search_entry(gh, parse_search("gh"), "").hit(SearchField::Title);
        CHECK(initials != nullptr && initials->ranges.size() == 2);  // G and H
        CHECK(search_entry(gh, parse_search("gh"), "").hit(SearchField::Notes) == nullptr);
    }

    // --- Filters ---
    {
        Entry e = make(1, "Arcade");
        e.tags = {"Games", "Personal"};
        e.url = "https://arcade.example.com";
        e.category_id = 3;
        CHECK(found(e, "tag:games"));
        CHECK(found(e, "tag:gam"));               // the start of a tag
        CHECK(!found(e, "tag:work"));
        CHECK(found(e, "tag:games tag:personal")); // both tags needed
        CHECK(found(e, "cat:fun", "Fun & Games"));
        CHECK(!found(e, "cat:work", "Fun & Games"));
        CHECK(found(e, "site:example"));
        CHECK(!found(e, "site:github"));
        CHECK(!found(e, "is:fav"));
        e.favorite = true;
        CHECK(found(e, "is:fav arc"));
        CHECK(!found(e, "no:password"));
        CHECK(!found(e, "no:website"));
        CHECK(!found(e, "no:category"));
        Entry bare = make(2, "Bare");
        bare.password.clear();
        CHECK(found(bare, "no:password no:website no:category"));
        CHECK(!found(bare, "cat:any"));            // no category: a category filter can't match
    }

    // --- Ranking ---
    {
        std::vector<Entry> entries = {
            make(1, "Demo Notes"),        // "bank" only in its notes
            make(2, "Piggy Bank"),        // a later word of the title
            make(3, "Bank Portal"),       // the start of the title
            make(4, "Banking Demo"),      // the start of the title too (same rank as 3: keeps order)
            make(5, "Library"),           // nowhere
            make(6, "Savings"),           // in the description
        };
        entries[0].notes = "old bank login";
        entries[5].subtitle = "Bank account";
        CHECK((ids(entries, {}, "bank") == std::vector<std::int64_t>{3, 4, 2, 6, 1}));
        CHECK((ids(entries, {}, "") == std::vector<std::int64_t>{1, 2, 3, 4, 5, 6}));  // empty: all, in order
        CHECK((ids(entries, {}, "zzz").empty()));
        // A category name is found through the categories list.
        entries[4].category_id = 9;
        const std::vector<Category> categories = {{9, "Reading", "book"}};
        CHECK((ids(entries, categories, "reading") == std::vector<std::int64_t>{5}));
        CHECK((ids(entries, categories, "cat:read") == std::vector<std::int64_t>{5}));
        // The exact title beats a title that only starts with it.
        std::vector<Entry> exact = {make(1, "Mail Archive"), make(2, "Mail")};
        CHECK((ids(exact, {}, "mail") == std::vector<std::int64_t>{2, 1}));
        // The whole phrase at the start of the title beats the same words scattered.
        std::vector<Entry> phrase = {make(1, "Bank Demo Old"), make(2, "Demo Bank")};
        CHECK((ids(phrase, {}, "demo bank") == std::vector<std::int64_t>{2, 1}));
    }

    // --- Highlighting any text ---
    {
        using Ranges = std::vector<std::pair<std::size_t, std::size_t>>;
        CHECK((highlight("Demo Bank", parse_search("bank demo")) == Ranges{{0, 4}, {5, 9}}));
        CHECK((highlight("Demo Bank", parse_search("de dem")) == Ranges{{0, 3}}));  // overlaps merge
        CHECK((highlight("Demo Bank", parse_search("zzz")).empty()));
        CHECK((highlight("Demo Bank", parse_search("is:fav")).empty()));             // filters mark nothing
        CHECK((highlight("bank.example.com", parse_search("example")) == Ranges{{5, 12}}));
    }

    // --- The list: searching ranks the rows; the sort only orders equal matches ---
    {
        std::vector<Entry> entries = {make(1, "Piggy Bank"), make(2, "Bank Zeta"), make(3, "Bank Alpha")};
        vault::core::EntryFilter filter;
        filter.query = "bank";
        const auto rows = vault::core::arrange(entries, filter, vault::core::ListTab::All,
                                               vault::core::SortOrder::NameAscending);
        CHECK((rows == std::vector<std::size_t>{2, 1, 0}));  // Bank Alpha, Bank Zeta (A to Z), then Piggy Bank
        filter.query.clear();
        const auto all = vault::core::arrange(entries, filter, vault::core::ListTab::All,
                                              vault::core::SortOrder::NameAscending);
        CHECK((all == std::vector<std::size_t>{2, 1, 0}));  // no search: A to Z as before
        filter.query = "piggy";
        CHECK(vault::core::count_tabs(entries, filter).all == 1);
    }

    return vault::test::result();
}
