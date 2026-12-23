#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include "core/entry.h"

namespace vault::core {

// What the Security Center's password check found, for is:weak, is:fair and is:reused (R5).
// Only credential ids: no password and no fingerprint. core/vault_audit.h's password_flags()
// makes it from an AuditReport; the caller hands it to the search (SearchQuery::password_flags).
struct PasswordFlags {
    std::unordered_set<std::int64_t> weak;    // Strength::Weak
    std::unordered_set<std::int64_t> fair;    // Strength::Fair
    std::unordered_set<std::int64_t> reused;  // shares its password with another credential
};
[[nodiscard]] bool operator==(const PasswordFlags& a, const PasswordFlags& b);
[[nodiscard]] bool operator!=(const PasswordFlags& a, const PasswordFlags& b);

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
//   is:weak  is:fair  is:reused  (what the password check found: SearchQuery::password_flags)
//   is:old  (a password not changed for a year: password_is_old, measured from SearchQuery::now)
//   in:title  in:description  in:website  in:username  in:tags  in:category  in:notes
//   (where to look; several can be given)
//   tag:streaming,work  cat:work,finance  (comma = either)   tag:"road trip"  (quotes: spaces)
//   updated:7d  updated:30d  updated:>1y (older than a year)
//   user:demo_user  (in the username; username: works too)
//   -word  (must not contain it)
// Words and filter values ignore capitals and accents ("cafe" finds "Café"). A word with an
// unknown "x:" prefix is searched as ordinary text.
// updated: how recently an entry was changed.
enum class UpdatedWithin { Any, Last7Days, Last30Days, OlderThanYear };

struct SearchQuery {
    std::vector<std::u32string> words;  // folded: lower case, accents removed
    std::vector<std::u32string> excluded;  // -word: must not be found (in the searched fields)
    // tag:a,b  (a tag starting with a OR b). Each tag: written is one group; all groups must hold.
    std::vector<std::vector<std::u32string>> tags;
    std::vector<std::vector<std::u32string>> categories;  // cat:a,b  (same, for the category name)
    std::vector<std::u32string> sites;  // site: (in the website)
    std::vector<std::u32string> users;  // user: (in the username)
    UpdatedWithin updated = UpdatedWithin::Any;  // updated:7d / 30d / >1y
    std::int64_t now = 0;  // Unix time to measure updated: from; set by the caller (0 = ignore updated:)
    bool favorites_only = false;
    bool without_password = false;
    bool without_website = false;
    bool without_category = false;
    // R5: is:weak (Strength::Weak only), is:fair (Fair only), is:reused, is:old.
    bool weak_only = false;
    bool fair_only = false;
    bool reused_only = false;
    bool old_only = false;  // needs `now` (while now is 0, is:old matches nothing)
    // What the password check found, set by the caller like `now`. While there is none (null:
    // nothing checked yet, or the vault is locked), is:weak, is:fair and is:reused match nothing.
    std::shared_ptr<const PasswordFlags> password_flags;
    // in:title, in:notes, ...: search only these fields (empty = every field). The words must
    // still all be found, but only in these fields.
    std::vector<SearchField> fields;

    // Nothing to find and no filter: every entry matches, in the usual order.
    [[nodiscard]] bool empty() const;
    // True if it has is:weak, is:fair or is:reused: its results change when password_flags does.
    [[nodiscard]] bool uses_password_flags() const { return weak_only || fair_only || reused_only; }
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
    // How many things it matched: each search word, each chosen tag it has (tag:a,b,c), and each
    // chosen category. More matches rank first; equal counts go by `score`.
    int matches = 0;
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

// --- Editing the search text (the filter chips write into it, keeping everything else) ---

// The search text split into its parts, as typed: words, filters ("tag:a,b"), quoted values
// kept whole ("tag:\"road trip\"").
[[nodiscard]] std::vector<std::string> search_tokens(const std::string& text);

// `text` with every `key:` filter removed (the key's other spellings too: cat:/category:,
// is:fav/is:favorite) and, if `values` is not empty, new ones added at the end. `joined`:
// one filter listing every value ("tag:a,b"); otherwise one per value ("in:title in:notes").
// Values with spaces or commas are put in quotes. `values` is the complete new set for the key.
// (On/off filters such as is:fav and no:password use set_switch.)
[[nodiscard]] std::string set_filter(const std::string& text, const std::string& key,
                                     const std::vector<std::string>& values, bool joined);

// `text` with every filter removed (tag:, cat:, is:, no:, in:, updated:, site:, user:), keeping
// the words, -words included. "Clear all" on the filter chips.
[[nodiscard]] std::string without_filters(const std::string& text);

// Adds or removes one value-less switch such as "is:fav", "is:weak" or "no:password".
[[nodiscard]] std::string set_switch(const std::string& text, const std::string& token, bool on);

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

// How one folded search word matches `text` (the same rules as an entry's fields: whole text,
// start, start of a word, initials, anywhere, a near miss), with the byte ranges to mark.
// For other searchable text, such as the command palette's settings and actions (core/command_search.h).
struct TextMatch {
    MatchKind kind = MatchKind::Exact;
    std::vector<std::pair<std::size_t, std::size_t>> ranges;
};
[[nodiscard]] std::optional<TextMatch> match_text(const std::string& text, const std::u32string& word);

}  // namespace vault::core
