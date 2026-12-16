#include <optional>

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
}  // namespace

int main() {
    const Entry e = make_entry();

    CHECK(matches(e, EntryFilter{}));                                // empty filter shows everything
    CHECK(matches(e, EntryFilter{2, ""}));                           // matching category
    CHECK(!matches(e, EntryFilter{3, ""}));                          // other category
    CHECK(matches(e, EntryFilter{std::nullopt, "mail"}));            // title, lower case
    CHECK(matches(e, EntryFilter{std::nullopt, "MAIL"}));            // any case
    CHECK(matches(e, EntryFilter{std::nullopt, "demo_u"}));          // username
    CHECK(matches(e, EntryFilter{std::nullopt, "example.com"}));     // URL
    CHECK(!matches(e, EntryFilter{std::nullopt, "zzz"}));            // no match
    CHECK(!matches(e, EntryFilter{std::nullopt, "Secret"}));         // never searches the password
    CHECK(!matches(e, EntryFilter{std::nullopt, "remember"}));       // never searches notes
    CHECK(!matches(e, EntryFilter{3, "mail"}));                      // category AND search must both match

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
    CHECK(!matches(uncategorized, EntryFilter{2, ""}));              // not under a category

    return vault::test::result();
}
