#pragma once

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "core/entry.h"

namespace vault::core {

// Where a search word was found, most important first. The password is never searched.
enum class SearchField { Title, Subtitle, Website, Username, Tags, Category, Notes };

// How well it matched, best first.
enum class MatchKind {
    Exact,      // the whole field ("netflix" = "Netflix")
    Prefix,     // the start of the field ("net")
    WordStart,  // the start of a word ("bank" in "Demo Bank", "hub" in "GitHub")
    Initials,   // the first letters of the words ("db" = "Demo Bank", "gh" = "GitHub")
    Contains,   // anywhere (2 letters or more)
    Fuzzy,      // a near miss: 1 typo in words of 4+ letters, 2 in words of 8+ ("netflx")
};

// What was typed, split into words to find and filters:
//   tag:work   cat:finance (or category:)   site:github   is:fav
//   no:password   no:website   no:category
//   in:title  in:description  in:website  in:username  in:tags  in:category  in:notes
//   (where to look; several can be given)
// Words and filter values ignore capitals and accents ("cafe" finds "Café"). A word with an
// unknown "x:" prefix is searched as ordinary text.
struct SearchQuery {
    std::vector<std::u32string> words;  // folded: lower case, accents removed
    std::vector<std::u32string> tags;   // tag:  (a tag starting with this)
    std::vector<std::u32string> categories;  // cat: (a category starting with this)
    std::vector<std::u32string> sites;  // site: (in the website)
    bool favorites_only = false;
    bool without_password = false;
    bool without_website = false;
    bool without_category = false;
    // in:title, in:notes, ...: search only these fields (empty = every field). The words must
    // still all be found, but only in these fields.
    std::vector<SearchField> fields;

    // Nothing to find and no filter: every entry matches, in the usual order.
    [[nodiscard]] bool empty() const;
    // True if `field` is searched (no in: = all are).
    [[nodiscard]] bool searches(SearchField field) const;
};

[[nodiscard]] SearchQuery parse_search(const std::string& text);

// The matched parts of one field, as byte ranges [first, second) of the field's text, for
// highlighting. (For Category: of the category's name.)
struct SearchHit {
    SearchField field = SearchField::Title;
    std::vector<std::pair<std::size_t, std::size_t>> ranges;
};

struct SearchResult {
    bool matched = false;
    int score = 0;  // lower = better
    std::vector<SearchHit> hits;  // the best place of each word, with its letters to mark
    // Every field any word was found in (not only the best ones), most important first.
    std::vector<SearchField> found_in;

    [[nodiscard]] const SearchHit* hit(SearchField field) const;  // nullptr if not found there
    // The most important field a word was found in (only meaningful when matched with words).
    [[nodiscard]] SearchField best_field() const;
};

// How one entry matches. `category_name` is the name of its category ("" if none).
[[nodiscard]] SearchResult search_entry(const Entry& entry, const SearchQuery& query,
                                        const std::string& category_name);

struct RankedEntry {
    std::size_t index = 0;  // in `entries`
    SearchResult result;
};

// The matching entries, best first. Equal matches keep their order in `entries`, so the
// caller's sort decides between them.
[[nodiscard]] std::vector<RankedEntry> search_entries(const std::vector<Entry>& entries,
                                                      const std::vector<Category>& categories,
                                                      const SearchQuery& query);

// Results split by where they were found: one group per searched field that holds a match,
// most important field first; each group best match first. An entry is listed in every
// group of a field it was found in, so it can appear more than once.
struct SearchGroup {
    SearchField field = SearchField::Title;
    std::vector<RankedEntry> entries;
};
[[nodiscard]] std::vector<SearchGroup> group_by_field(const std::vector<RankedEntry>& ranked);

// The name used for a field in in: and in labels: "title", "description", "website",
// "username", "tags", "category", "notes".
[[nodiscard]] const char* field_name(SearchField field);

// The letters to mark in `text` for this search, as byte ranges [first, second), in order and
// not overlapping. Each word marks its best match in the text (near misses mark the whole word).
[[nodiscard]] std::vector<std::pair<std::size_t, std::size_t>> highlight(const std::string& text,
                                                                         const SearchQuery& query);

// Text folded for comparing: lower case and accents removed (Latin letters), so "Café" -> "cafe".
// Exposed for tests and for the filter menu.
[[nodiscard]] std::u32string fold(const std::string& text);

}  // namespace vault::core
