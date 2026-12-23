#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "check.h"
#include "core/entry_filter.h"
#include "core/entry_list.h"
#include "core/search.h"

using vault::core::arrange;
using vault::core::Category;
using vault::core::Entry;
using vault::core::SortOrder;
using vault::core::ListTab;
using vault::core::EntryFilter;
using vault::core::fold;
using vault::core::highlight;
using vault::core::MatchKind;
using vault::core::parse_search;
using vault::core::search_entries;
using vault::core::search_entry;
using vault::core::SearchField;
using vault::core::SearchQuery;
using vault::core::SearchResult;

namespace {

Entry make(std::int64_t id, const std::string& title) {  // synthetic test data only
    Entry e;
    e.id = id;
    e.title = title;
    e.has_password = true;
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
        CHECK(q.tags == (std::vector<std::vector<std::u32string>>{{U"work"}}));
        CHECK(q.categories == (std::vector<std::vector<std::u32string>>{{U"fin"}}));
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
        bare.has_password = false;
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

    // --- Where to look: in: and found_in ---
    {
        Entry e = make(1, "Work Chat");
        e.notes = "work laptop login";
        e.subtitle = "Team messages";
        const SearchQuery inNotes = parse_search("in:notes work");
        CHECK(inNotes.words.size() == 1);
        CHECK((inNotes.fields == std::vector<SearchField>{SearchField::Notes}));
        CHECK(parse_search("in:desc in:note in:desc x").fields.size() == 2);       // no repeats
        CHECK(parse_search("in:nowhere").words.size() == 1);                       // unknown: a word
        CHECK(search_entry(e, inNotes, "").matched);
        CHECK(search_entry(e, parse_search("in:notes chat"), "").matched == false);  // only in the title
        CHECK(search_entry(e, parse_search("in:title in:notes laptop"), "").matched);
        // Every field a word was found in, not only the best one.
        const SearchResult all = search_entry(e, parse_search("work"), "Work");
        CHECK((all.found_in == std::vector<SearchField>{SearchField::Title, SearchField::Category, SearchField::Notes}));
        CHECK(all.best_field() == SearchField::Title);
        // Restricted: found_in lists only the searched fields.
        const SearchResult some = search_entry(e, parse_search("in:notes in:category work"), "Work");
        CHECK((some.found_in == std::vector<SearchField>{SearchField::Category, SearchField::Notes}));

        // Grouping: one group per field, an entry in each group it was found in.
        std::vector<Entry> entries = {e, make(2, "Notes Only"), make(3, "Unrelated")};
        entries[1].notes = "old work account";
        const auto groups = vault::core::group_by_field(
            search_entries(entries, {}, parse_search("in:title in:notes work")));
        CHECK(groups.size() == 2);
        CHECK(groups[0].field == SearchField::Title && groups[0].entries.size() == 1);
        CHECK(groups[1].field == SearchField::Notes && groups[1].entries.size() == 2);  // Work Chat again
        CHECK(std::string(vault::core::field_name(SearchField::Subtitle)) == "description");

        // The list filter: chips (search_fields) add to typed in:.
        vault::core::EntryFilter filter;
        filter.query = "chat";
        filter.search_fields = {SearchField::Notes};
        CHECK(!vault::core::matches(e, filter));
        filter.search_fields = {SearchField::Title};
        CHECK(vault::core::matches(e, filter));
    }

    // --- F1: either-lists, quotes, -word, updated:, editing the text ---
    {
        const SearchQuery q = parse_search("tag:streaming,work cat:\"my stuff\",finance -old updated:30d bank");
        CHECK((q.tags == std::vector<std::vector<std::u32string>>{{U"streaming", U"work"}}));
        CHECK((q.categories == std::vector<std::vector<std::u32string>>{{U"my stuff", U"finance"}}));
        CHECK((q.excluded == std::vector<std::u32string>{U"old"}));
        CHECK(q.updated == vault::core::UpdatedWithin::Last30Days);
        CHECK((q.words == std::vector<std::u32string>{U"bank"}));
        CHECK(parse_search("updated:soon").words.size() == 1);    // unknown period: a word
        CHECK(parse_search("tag:").words.size() == 1);            // no value: a word
        CHECK(parse_search("-").words.size() == 1);               // a lone minus is a word
        CHECK(!parse_search("-old").empty());

        Entry a = make(1, "Stream One");
        a.tags = {"Streaming"};
        Entry b = make(2, "Work Two");
        b.tags = {"Work"};
        Entry c = make(3, "Other Three");
        c.tags = {"Gaming"};
        const SearchQuery either = parse_search("tag:streaming,work");
        CHECK(search_entry(a, either, "").matched);
        CHECK(search_entry(b, either, "").matched);
        CHECK(!search_entry(c, either, "").matched);
        CHECK(!search_entry(a, parse_search("tag:streaming tag:work"), "").matched);  // separate = both

        CHECK(search_entry(a, parse_search("cat:\"my stuff\""), "My Stuff").matched == false);  // no category id
        a.category_id = 7;
        CHECK(search_entry(a, parse_search("cat:\"my stuff\",work"), "My Stuff").matched);

        // -word: a clear match anywhere searched drops it; a near miss doesn't.
        Entry d = make(4, "Demo Bank");
        d.notes = "old account";
        CHECK(!search_entry(d, parse_search("demo -old"), "").matched);
        CHECK(search_entry(d, parse_search("demo -old in:title"), "").matched);  // notes not searched
        CHECK(search_entry(d, parse_search("demo -bnak"), "").matched);          // a typo excludes nothing
        CHECK(!search_entry(d, parse_search("-bank"), "").matched);              // only exclusions

        // updated: measured from query.now (ignored while now is 0).
        constexpr std::int64_t kDay = 24 * 60 * 60;
        Entry fresh = make(5, "Fresh");
        fresh.updated_at = 1000 * kDay;
        Entry stale = make(6, "Stale");
        stale.updated_at = 500 * kDay;
        SearchQuery recent = parse_search("updated:7d");
        CHECK(search_entry(stale, recent, "").matched);   // now = 0: no date filter
        recent.now = 1003 * kDay;
        CHECK(search_entry(fresh, recent, "").matched);
        CHECK(!search_entry(stale, recent, "").matched);
        SearchQuery old = parse_search("updated:>1y");
        old.now = 1003 * kDay;
        CHECK(search_entry(stale, old, "").matched);
        CHECK(!search_entry(fresh, old, "").matched);

        // Editing the text: only the key's own filters change; the rest stays in order.
        using vault::core::set_filter;
        using vault::core::set_switch;
        using vault::core::search_tokens;
        CHECK((search_tokens("bank  tag:\"road trip\",x  is:fav") ==
               std::vector<std::string>{"bank", "tag:\"road trip\",x", "is:fav"}));
        CHECK(set_filter("bank is:fav", "tag", {"Streaming", "Road Trip"}, true) ==
              "bank is:fav tag:Streaming,\"Road Trip\"");
        CHECK(set_filter("tag:a bank tag:b", "tag", {"c"}, true) == "bank tag:c");
        CHECK(set_filter("tag:a bank", "tag", {}, true) == "bank");
        CHECK(set_filter("category:Work bank", "cat", {"Finance"}, true) == "bank cat:Finance");
        CHECK(set_filter("bank in:notes", "in", {"title", "notes"}, false) == "bank in:title in:notes");
        CHECK(set_switch("bank", "is:fav", true) == "bank is:fav");
        CHECK(set_switch("bank is:Favourite", "is:fav", false) == "bank");
        CHECK(set_switch("no:site bank", "no:website", false) == "bank");
        CHECK(set_switch("bank is:fav", "is:fav", true) == "bank is:fav");  // never twice
        CHECK(vault::core::without_filters("bank tag:a,b is:fav -old in:notes updated:7d no:site x:y") ==
              "bank -old x:y");  // x:y is an unknown prefix: an ordinary word
        // user: / username: look in the username only.
        Entry u = make(9, "Mail Demo");
        u.username = "demo_user";
        CHECK(search_entry(u, parse_search("user:demo"), "").matched);
        CHECK(search_entry(u, parse_search("username:USER"), "").matched);
        CHECK(!search_entry(u, parse_search("user:mail"), "").matched);  // the title is not the username
        CHECK(set_filter("user:a bank username:b", "user", {"c"}, true) == "bank user:c");
        CHECK(vault::core::without_filters("bank user:x") == "bank");
        // What the chips write is read back the same way.
        const SearchQuery round = parse_search(set_filter("x", "tag", {"Road Trip", "Work"}, true));
        CHECK((round.tags == std::vector<std::vector<std::u32string>>{{U"road trip", U"work"}}));
    }

    // --- More matches rank higher (tags ticked, words typed) ---
    {
        Entry one = make(1, "Alpha");
        one.tags = {"Home"};
        Entry three = make(2, "Bravo");
        three.tags = {"Home", "Work", "Travel"};
        Entry two = make(3, "Charlie Demo");
        two.tags = {"Home", "Work"};
        Entry none = make(4, "Delta");
        none.tags = {"Games"};
        const std::vector<Entry> entries = {one, three, two, none};
        EntryFilter filter;
        filter.query = "tag:home,work,travel";
        CHECK(search_entry(three, parse_search(filter.query), "").matches == 3);
        CHECK((arrange(entries, filter, ListTab::All, SortOrder::Custom) == std::vector<std::size_t>{1, 2, 0}));
        CHECK((arrange(entries, filter, ListTab::All, SortOrder::NameDescending) == std::vector<std::size_t>{1, 2, 0}));
        // Every typed word must be found as well: only the item with "demo" is left.
        filter.query = "tag:home,work,travel demo";
        CHECK((arrange(entries, filter, ListTab::All, SortOrder::Custom) == std::vector<std::size_t>{2}));
        // Equal counts keep the chosen sort.
        filter.query = "tag:home";
        CHECK((arrange(entries, filter, ListTab::All, SortOrder::NameDescending) == std::vector<std::size_t>{2, 1, 0}));
        // The palette's search ranks the same way.
        const auto ranked = vault::core::search_entries(entries, {}, parse_search("tag:travel,work,home"));
        CHECK(ranked.size() == 3 && ranked[0].index == 1 && ranked[1].index == 2 && ranked[2].index == 0);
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

    // --- R5: is:weak, is:fair, is:reused (from the password check) and is:old ---
    {
        using vault::core::PasswordFlags;
        const SearchQuery q = parse_search("bank IS:Weak is:fair is:reused is:old");
        CHECK(q.weak_only && q.fair_only && q.reused_only && q.old_only);
        CHECK((q.words == std::vector<std::u32string>{U"bank"}));
        CHECK(q.uses_password_flags());
        CHECK(!parse_search("is:old").uses_password_flags());  // old needs no check, only the dates
        CHECK(!parse_search("is:weak").empty());
        CHECK(!parse_search("is:old").empty());
        CHECK(parse_search("is:strong").words.size() == 1);  // unknown: an ordinary word
        CHECK(vault::core::without_filters("bank is:weak is:reused is:old is:fair") == "bank");
        CHECK(vault::core::set_switch("bank is:weak", "is:weak", false) == "bank");
        CHECK(vault::core::set_switch("bank", "is:reused", true) == "bank is:reused");
        CHECK(vault::core::set_switch("bank is:Reused", "is:reused", true) == "bank is:reused");  // never twice

        Entry weak = make(1, "Weak One");
        Entry fair = make(2, "Fair Two");
        Entry reused = make(3, "Reused Three");
        Entry fine = make(4, "Fine Four");
        const std::vector<Entry> entries = {weak, fair, reused, fine};
        PasswordFlags flags;
        flags.weak = {1};
        flags.fair = {2};
        flags.reused = {1, 3};

        SearchQuery query = parse_search("is:weak");
        CHECK(!search_entry(weak, query, "").matched);  // no check yet: matches nothing
        query.password_flags = std::make_shared<const PasswordFlags>(flags);
        CHECK(search_entry(weak, query, "").matched);
        CHECK(!search_entry(fair, query, "").matched);
        CHECK(!search_entry(fine, query, "").matched);

        // Through the list's filter, which hands the flags on.
        EntryFilter filter;
        filter.query = "is:reused";
        CHECK(arrange(entries, filter, ListTab::All, SortOrder::Custom).empty());
        CHECK(vault::core::count_tabs(entries, filter).all == 0);
        filter.password_flags = std::make_shared<const PasswordFlags>(flags);
        CHECK((arrange(entries, filter, ListTab::All, SortOrder::Custom) == std::vector<std::size_t>{0, 2}));
        CHECK(vault::core::count_tabs(entries, filter).all == 2);
        CHECK(vault::core::search_query(filter).password_flags == filter.password_flags);
        filter.query = "is:fair";
        CHECK((arrange(entries, filter, ListTab::All, SortOrder::Custom) == std::vector<std::size_t>{1}));
        filter.query = "is:reused three";  // with words: both must hold
        CHECK((arrange(entries, filter, ListTab::All, SortOrder::Custom) == std::vector<std::size_t>{2}));
        CHECK(vault::core::matches(reused, filter));
        CHECK(!vault::core::matches(weak, filter));

        // is:old: from the password's date, measured from `now` (0: can't tell, nothing).
        constexpr std::int64_t kDay = 24 * 60 * 60;
        Entry old = make(5, "Old Five");
        old.created_at = 100 * kDay;
        Entry changed = make(6, "Changed Six");
        changed.created_at = 100 * kDay;
        changed.password_changed_at = 600 * kDay;  // set again lately
        Entry none = make(7, "None Seven");
        none.created_at = 100 * kDay;
        none.has_password = false;
        SearchQuery stale = parse_search("is:old");
        CHECK(!search_entry(old, stale, "").matched);
        stale.now = 700 * kDay;
        CHECK(search_entry(old, stale, "").matched);
        CHECK(!search_entry(changed, stale, "").matched);
        CHECK(!search_entry(none, stale, "").matched);  // no password: nothing to change
    }

    return vault::test::result();
}
