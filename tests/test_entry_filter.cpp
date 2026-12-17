#include <optional>
#include <string>

#include "check.h"
#include "core/entry_filter.h"

using vault::core::Entry;
using vault::core::EntryFilter;
using vault::core::matches;

namespace {
Entry make_entry() {  // synthetic test data only
    Entry e;
    e.id = 1;
    e.title = "Example Mail";
    e.username = "demo_user";
    e.password = "synthetic-Secret-42";
    e.url = "https://mail.example.com";
    e.notes = "remember this";
    e.category_id = 2;
    return e;
}
// A filter with just a category and a search text (the other parts left at "any").
EntryFilter filter_for(std::optional<std::int64_t> category, const std::string& query) {
    EntryFilter filter;
    filter.category_id = category;
    filter.query = query;
    return filter;
}
}  // namespace

int main() {
    const Entry e = make_entry();

    CHECK(matches(e, EntryFilter{}));                                // empty filter shows everything
    CHECK(matches(e, filter_for(2, "")));                           // matching category
    CHECK(!matches(e, filter_for(3, "")));                          // other category
    CHECK(matches(e, filter_for(std::nullopt, "mail")));            // title, lower case
    CHECK(matches(e, filter_for(std::nullopt, "MAIL")));            // any case
    CHECK(matches(e, filter_for(std::nullopt, "demo_u")));          // username
    CHECK(matches(e, filter_for(std::nullopt, "example.com")));     // URL
    CHECK(!matches(e, filter_for(std::nullopt, "zzz")));            // no match
    CHECK(!matches(e, filter_for(std::nullopt, "Secret")));         // never searches the password
    CHECK(matches(e, filter_for(std::nullopt, "remember")));        // notes are searched too (ranked last)
    CHECK(matches(e, filter_for(std::nullopt, "maill")));           // a near miss
    CHECK(matches(e, filter_for(std::nullopt, "tag:none")) == false);  // a typed filter
    CHECK(matches(e, filter_for(std::nullopt, "work"), "Work"));    // the category's name
    CHECK(!matches(e, filter_for(3, "mail")));                      // category AND search must both match

    // Favorites.
    EntryFilter favorites;
    favorites.favorites_only = true;
    CHECK(!matches(e, favorites));                                   // e is not a favorite

    Entry starred = e;
    starred.favorite = true;
    CHECK(matches(starred, favorites));
    CHECK(matches(starred, EntryFilter{}));                          // still listed under All Items

    favorites.query = "mail";
    CHECK(matches(starred, favorites));                              // favorites AND search
    favorites.query = "zzz";
    CHECK(!matches(starred, favorites));
    favorites.query = "Secret";
    CHECK(!matches(starred, favorites));                             // still never the password

    Entry uncategorized = e;
    uncategorized.category_id.reset();
    CHECK(matches(uncategorized, EntryFilter{}));                    // shows under All items
    CHECK(!matches(uncategorized, filter_for(2, "")));              // not under a category

    // Tags: the entry needs at least one of the chosen tags.
    Entry tagged = make_entry();
    tagged.tags = {"Streaming", "Personal"};
    EntryFilter byTag;
    byTag.tags = {"Personal"};
    CHECK(matches(tagged, byTag));
    byTag.tags = {"Work", "Streaming"};
    CHECK(matches(tagged, byTag));
    byTag.tags = {"Work"};
    CHECK(!matches(tagged, byTag));
    CHECK(!matches(make_entry(), byTag));  // no tags at all

    // Without a password / without a website.
    EntryFilter missing;
    missing.without_password = true;
    CHECK(!matches(make_entry(), missing));
    Entry noPassword = make_entry();
    noPassword.password.clear();
    CHECK(matches(noPassword, missing));
    missing.without_password = false;
    missing.without_website = true;
    CHECK(!matches(make_entry(), missing));
    Entry noWebsite = make_entry();
    noWebsite.url.clear();
    CHECK(matches(noWebsite, missing));
    missing.without_password = true;  // both: only an entry missing both
    CHECK(!matches(noWebsite, missing));
    noWebsite.password.clear();
    CHECK(matches(noWebsite, missing));

    return vault::test::result();
}
