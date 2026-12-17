#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "core/entry.h"
#include "core/entry_filter.h"

namespace vault::core {

// The tabs above the entry list. They narrow down whatever the sidebar and search show.
enum class ListTab {
    All,
    Favorites,  // only favourites
    Recent,     // only entries used at least once (copied, revealed, opened), newest first
};

enum class SortOrder {
    Custom,           // "My order": the user's own arrangement (the order of the entries vector)
    NameAscending,    // A to Z (ignoring case)
    NameDescending,   // Z to A
    RecentlyUpdated,  // newest change first
    RecentlyAdded,    // newest entry first
};

// Which entries to list, in order, as positions in `entries`: those that pass `filter` and
// `tab`, sorted by `sort`. The Recent tab always lists the most recently used first and
// ignores `sort`. Ties keep a stable order (by id). While `filter.query` is set, the best
// matches come first (see search.h) and `sort` only orders equal matches. `categories` gives
// the category names the search can find.
[[nodiscard]] std::vector<std::size_t> arrange(const std::vector<Entry>& entries, const EntryFilter& filter,
                                               ListTab tab, SortOrder sort,
                                               const std::vector<Category>& categories = {});

// How many entries each tab would list for this filter.
struct TabCounts {
    std::size_t all = 0;
    std::size_t favorites = 0;
    std::size_t recent = 0;
};
[[nodiscard]] TabCounts count_tabs(const std::vector<Entry>& entries, const EntryFilter& filter,
                                   const std::vector<Category>& categories = {});

// Every tag used by any entry, once each, sorted A to Z ignoring case.
[[nodiscard]] std::vector<std::string> all_tags(const std::vector<Entry>& entries);

// Flips the favourite mark of the entry with this id. Returns false if there is no such
// entry. (Not an edit of the entry's contents: updated_at stays as it is.)
bool toggle_favorite(std::vector<Entry>& entries, std::int64_t id);

// Records that the entry was just used (copied, revealed or opened) at Unix time `now`.
// Returns false if there is no such entry.
bool mark_used(std::vector<Entry>& entries, std::int64_t id, std::int64_t now);

// Rearranges `entries` into the order `sort` would show them in (all entries, no filter), so
// that order becomes the user's own ("My order"). Custom leaves them as they are.
void adopt_order(std::vector<Entry>& entries, SortOrder sort);

// "My order": moves the entry `id` to just before (or, with `after`, just after) the entry
// `neighbour_id`; every other entry keeps its order. Returns false (and changes nothing) if
// either id is unknown or they are the same entry.
bool move_entry(std::vector<Entry>& entries, std::int64_t id, std::int64_t neighbour_id, bool after);

// Picks one of `colours` colours for a title's monogram: the same title always gets the
// same colour, and different titles are spread over all of them. `colours` must be > 0.
[[nodiscard]] std::size_t monogram_colour(const std::string& title, std::size_t colours);

}  // namespace vault::core
