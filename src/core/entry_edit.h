#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/entry.h"

namespace vault::core {

// Adding, editing and deleting items (M8). The editor works on an EntryDraft,
// the fields a user can change; these functions check a draft and apply it to the vault.
// (Until real storage, M14-M16, everything lives in memory only; secure wiping comes in M16.)

inline constexpr std::size_t kMaxTitleLength = 64;  // characters
inline constexpr std::size_t kMaxSubtitleLength = 45;  // the description: it must fit beside the row's buttons
inline constexpr std::size_t kMaxTagLength = 24;    // characters
inline constexpr std::size_t kMaxTags = 10;         // per item
inline constexpr std::size_t kMaxNotesLength = 2000;  // characters
inline constexpr std::size_t kMaxUsernameLength = 254;        // the longest valid email address
inline constexpr std::size_t kMaxWebsiteLength = 512;         // room for long sign-in addresses
inline constexpr std::size_t kMaxStoredPasswordLength = 256;  // no site accepts more; stops a pasted paragraph

// The fields the editor can change.
struct EntryDraft {
    std::string title;
    std::string subtitle;  // the short description under the title
    std::string username;
    std::string password;
    std::string url;
    std::string notes;
    std::optional<std::int64_t> category_id;
    std::vector<std::string> tags;
    bool favorite = false;  // changing only this doesn't count as an edit (see update_entry)
    // The editor changed the password field. From M16 entries no longer hold their password
    // (it stays encrypted in the vault file), so update_entry can't compare old and new itself:
    // the editor, which saw both, says so here. A password change counts as an edit.
    bool password_edited = false;
};

// Why a draft can't be saved (None = it can). Checked in this order.
enum class EntryProblem {
    None,
    NoTitle,         // the title is empty after trimming spaces
    TitleTooLong,    // more than kMaxTitleLength characters
    TitleNoLetters,  // only symbols or emoji
    SubtitleTooLong, // the description is longer than kMaxSubtitleLength characters
    NotesTooLong,    // the notes are longer than kMaxNotesLength characters
    UsernameTooLong, // more than kMaxUsernameLength characters
    WebsiteTooLong,  // more than kMaxWebsiteLength characters
    PasswordTooLong, // more than kMaxStoredPasswordLength characters
    BadWebsite,      // not empty, and not an http(s) address with a real host (see has_real_host)
    TooManyTags,     // more than kMaxTags
};

// Why a tag can't be added (None = it can).
enum class TagProblem {
    None,
    Empty,      // nothing left after trimming spaces
    TooLong,    // more than kMaxTagLength characters
    NoLetters,  // only symbols or emoji
    Duplicate,  // the item already has it (ignoring upper/lower case)
    TooMany,    // the item already has kMaxTags tags
};

// The draft for an existing item (to start editing it).
[[nodiscard]] EntryDraft draft_from(const Entry& entry);

// The website as it will be stored. Spaces at the ends are removed; an address without a
// scheme gets "https://" ("github.com" -> "https://github.com", "example.com:8443/x" too).
// Something that already names another scheme ("javascript:...", "mailto:...", "file:///...")
// is left as it is, so validate_entry() refuses it. Empty stays empty.
[[nodiscard]] std::string normalize_website(const std::string& url);

[[nodiscard]] EntryProblem validate_entry(const EntryDraft& draft);
[[nodiscard]] TagProblem validate_tag(const std::string& tag, const std::vector<std::string>& existing);

// Adds a new item from a (valid) draft at the top of the list ("My order"): the title, tags
// and website are cleaned, created and updated are `now`. Returns its new id.
std::int64_t add_entry(std::vector<Entry>& entries, const EntryDraft& draft, std::int64_t now);

// Applies a (valid) draft to item `id`. "Updated" becomes `now` only if something actually
// changed; the favourite is applied but, like the list's star, doesn't count as a change.
// Dates created and last used are kept. A password change counts (draft.password_edited, or a
// different password or has_password). The entry's has_password comes from the draft's password.
// Returns false if no item has `id`.
bool update_entry(std::vector<Entry>& entries, std::int64_t id, const EntryDraft& draft, std::int64_t now);

// Every tag the items use now, once each (ignoring upper/lower case; the first spelling
// found is kept), in alphabetical order. This is the "tag history" the editor suggests from:
// it is worked out from the items, so a tag no item has any more is simply gone.
[[nodiscard]] std::vector<std::string> tags_in_use(const std::vector<Entry>& entries);

// Every username the items use, once each (ignoring upper/lower case; the first spelling found
// is kept), the most used first and then A-Z. Empty usernames are skipped. The editor
// suggests from it.
[[nodiscard]] std::vector<std::string> usernames_in_use(const std::vector<Entry>& entries);

// The tags from `known` worth suggesting while `typed` is being typed: those containing it
// (ignoring case and spaces at the ends), the ones starting with it first, minus any in
// `exclude` (the item's own tags). With nothing typed: all of them, minus `exclude`.
[[nodiscard]] std::vector<std::string> suggest_tags(const std::vector<std::string>& known, const std::string& typed,
                                                    const std::vector<std::string>& exclude);

// A deleted item and where it was, so Undo can put it back exactly.
struct RemovedEntry {
    Entry entry;
    std::size_t position = 0;
};

// Removes item `id` and hands it back (for Undo). Nothing, if no item has `id`.
std::optional<RemovedEntry> remove_entry(std::vector<Entry>& entries, std::int64_t id);

// Undo: puts a removed item back at its old position (or last, if the list got shorter).
// If its id was taken in the meantime (an item added after the delete), it gets a new one.
// Returns the id it has now.
std::int64_t restore_entry(std::vector<Entry>& entries, RemovedEntry removed);

// --- Several credentials at once (X1) ---
// Each changes only the listed ids that exist; the others are left alone. Each returns the ids it
// changed (in the list's order), which are the ones to save.

// Puts them in `category` (empty = Uncategorized). Their "updated" date becomes `now`.
std::vector<std::int64_t> move_entries(std::vector<Entry>& entries, const std::vector<std::int64_t>& ids,
                                       std::optional<std::int64_t> category, std::int64_t now);
// Marks them favourites (or not). Like the star, this isn't an edit: dates stay.
std::vector<std::int64_t> set_favorites(std::vector<Entry>& entries, const std::vector<std::int64_t>& ids,
                                        bool favorite);
// Removes them, for Undo: each with its position in the list as it was before any was removed.
std::vector<RemovedEntry> remove_entries(std::vector<Entry>& entries, const std::vector<std::int64_t>& ids);
// Undo: puts them all back at their old positions (see restore_entry). Returns their ids now.
std::vector<std::int64_t> restore_entries(std::vector<Entry>& entries, std::vector<RemovedEntry> removed);

}  // namespace vault::core
