#include "core/entry_edit.h"

#include <algorithm>
#include <cctype>
#include <utility>

#include "core/text_rules.h"
#include "core/url.h"

namespace vault::core {

namespace {

// Tags as stored: trimmed, empty ones dropped.
std::vector<std::string> clean_tags(const std::vector<std::string>& tags) {
    std::vector<std::string> cleaned;
    for (const std::string& tag : tags) {
        std::string t = trim(tag);
        if (!t.empty()) {
            cleaned.push_back(std::move(t));
        }
    }
    return cleaned;
}

// Copies a draft's fields into an entry, cleaned the way they are stored.
void apply(Entry& entry, const EntryDraft& draft) {
    entry.title = trim(draft.title);
    entry.subtitle = trim(draft.subtitle);
    entry.username = draft.username;  // kept exactly: spaces can matter in a username
    entry.has_password = !draft.password.empty();  // the password itself is stored apart (VaultSession)
    entry.url = normalize_website(draft.url);
    entry.notes = draft.notes;
    entry.category_id = draft.category_id;
    entry.tags = clean_tags(draft.tags);
    entry.favorite = draft.favorite;
}

std::int64_t next_id(const std::vector<Entry>& entries) {
    std::int64_t next = 1;
    for (const Entry& entry : entries) {
        next = std::max(next, entry.id + 1);
    }
    return next;
}

}  // namespace

EntryDraft draft_from(const Entry& entry) {
    // The password isn't in the entry: the caller fills it in (VaultSession::password_of) if needed.
    return EntryDraft{entry.title, entry.subtitle,    entry.username, std::string(), entry.url,
                      entry.notes, entry.category_id, entry.tags,     entry.favorite, false};
}

std::string normalize_website(const std::string& url) {
    const std::string text = trim(url);
    if (text.empty() || text.find("://") != std::string::npos) {
        return text;
    }
    // "name:rest" before any '/': a scheme ("mailto:", "javascript:"), unless "rest" is a
    // port number ("example.com:8443").
    const auto colon = text.find(':');
    const auto slash = text.find('/');
    if (colon != std::string::npos && (slash == std::string::npos || colon < slash)) {
        const std::string after = text.substr(colon + 1, (slash == std::string::npos ? text.size() : slash) - colon - 1);
        const bool port = !after.empty() && std::all_of(after.begin(), after.end(), [](char c) {
            return std::isdigit(static_cast<unsigned char>(c)) != 0;
        });
        if (!port) {
            return text;  // another scheme: left alone, so it is refused
        }
    }
    return "https://" + text;
}

EntryProblem validate_entry(const EntryDraft& draft) {
    const std::string title = trim(draft.title);
    if (title.empty()) {
        return EntryProblem::NoTitle;
    }
    if (utf8_length(title) > kMaxTitleLength) {
        return EntryProblem::TitleTooLong;
    }
    if (!has_letter_or_digit(title)) {
        return EntryProblem::TitleNoLetters;
    }
    if (utf8_length(trim(draft.subtitle)) > kMaxSubtitleLength) {
        return EntryProblem::SubtitleTooLong;
    }
    if (utf8_length(draft.notes) > kMaxNotesLength) {
        return EntryProblem::NotesTooLong;
    }
    if (utf8_length(trim(draft.username)) > kMaxUsernameLength) {
        return EntryProblem::UsernameTooLong;
    }
    if (utf8_length(draft.password) > kMaxStoredPasswordLength) {  // spaces count: they can be part of it
        return EntryProblem::PasswordTooLong;
    }
    if (utf8_length(trim(draft.url)) > kMaxWebsiteLength) {
        return EntryProblem::WebsiteTooLong;
    }
    const std::string url = normalize_website(draft.url);
    if (!url.empty() && (!is_openable_web_url(url) || !has_real_host(url))) {
        return EntryProblem::BadWebsite;
    }
    if (clean_tags(draft.tags).size() > kMaxTags) {
        return EntryProblem::TooManyTags;
    }
    return EntryProblem::None;
}

TagProblem validate_tag(const std::string& tag, const std::vector<std::string>& existing) {
    const std::string cleaned = trim(tag);
    if (cleaned.empty()) {
        return TagProblem::Empty;
    }
    if (utf8_length(cleaned) > kMaxTagLength) {
        return TagProblem::TooLong;
    }
    if (!has_letter_or_digit(cleaned)) {
        return TagProblem::NoLetters;
    }
    const std::string key = ascii_lower(cleaned);
    for (const std::string& other : existing) {
        if (ascii_lower(trim(other)) == key) {
            return TagProblem::Duplicate;
        }
    }
    if (existing.size() >= kMaxTags) {
        return TagProblem::TooMany;
    }
    return TagProblem::None;
}

std::int64_t add_entry(std::vector<Entry>& entries, const EntryDraft& draft, std::int64_t now) {
    Entry entry;
    entry.id = next_id(entries);
    apply(entry, draft);
    entry.created_at = now;
    entry.updated_at = now;
    entry.password_changed_at = entry.has_password ? now : 0;
    entries.insert(entries.begin(), entry);  // new items start at the top of "My order"
    return entry.id;
}

bool update_entry(std::vector<Entry>& entries, std::int64_t id, const EntryDraft& draft, std::int64_t now) {
    const auto it = std::find_if(entries.begin(), entries.end(), [id](const Entry& e) { return e.id == id; });
    if (it == entries.end()) {
        return false;
    }
    Entry changed = *it;
    apply(changed, draft);
    if (!draft.password_edited) {
        changed.has_password = it->has_password;  // the password wasn't touched: it is still there (or not)
    } else {
        changed.password_changed_at = changed.has_password ? now : 0;  // a new password starts a new age
    }
    const bool same = changed.title == it->title && changed.subtitle == it->subtitle
                      && changed.username == it->username && !draft.password_edited
                      && changed.has_password == it->has_password
                      && changed.url == it->url && changed.notes == it->notes
                      && changed.category_id == it->category_id && changed.tags == it->tags;
    if (!same) {
        changed.updated_at = now;
        *it = std::move(changed);
    } else {
        it->favorite = changed.favorite;  // the star alone isn't an edit
    }
    return true;
}

std::vector<std::string> tags_in_use(const std::vector<Entry>& entries) {
    std::vector<std::string> tags;
    std::vector<std::string> seen;  // lower case
    for (const Entry& entry : entries) {
        for (const std::string& tag : entry.tags) {
            const std::string key = ascii_lower(trim(tag));
            if (key.empty() || std::find(seen.begin(), seen.end(), key) != seen.end()) {
                continue;
            }
            seen.push_back(key);
            tags.push_back(trim(tag));
        }
    }
    std::sort(tags.begin(), tags.end(),
              [](const std::string& a, const std::string& b) { return ascii_lower(a) < ascii_lower(b); });
    return tags;
}

std::vector<std::string> suggest_tags(const std::vector<std::string>& known, const std::string& typed,
                                      const std::vector<std::string>& exclude) {
    const std::string needle = ascii_lower(trim(typed));
    std::vector<std::string> starting;
    std::vector<std::string> containing;
    for (const std::string& tag : known) {
        const std::string key = ascii_lower(tag);
        const bool excluded = std::any_of(exclude.begin(), exclude.end(),
                                          [&key](const std::string& other) { return ascii_lower(trim(other)) == key; });
        if (excluded) {
            continue;
        }
        const std::size_t at = key.find(needle);
        if (at == 0) {
            starting.push_back(tag);
        } else if (at != std::string::npos) {
            containing.push_back(tag);
        }
    }
    starting.insert(starting.end(), containing.begin(), containing.end());
    return starting;
}

std::optional<RemovedEntry> remove_entry(std::vector<Entry>& entries, std::int64_t id) {
    const auto it = std::find_if(entries.begin(), entries.end(), [id](const Entry& e) { return e.id == id; });
    if (it == entries.end()) {
        return std::nullopt;
    }
    RemovedEntry removed{std::move(*it), static_cast<std::size_t>(it - entries.begin())};
    entries.erase(it);
    return removed;
}

std::int64_t restore_entry(std::vector<Entry>& entries, RemovedEntry removed) {
    const std::int64_t id = removed.entry.id;
    if (std::any_of(entries.begin(), entries.end(), [id](const Entry& e) { return e.id == id; })) {
        removed.entry.id = next_id(entries);  // ids must stay unique
    }
    const std::int64_t restoredId = removed.entry.id;
    const std::size_t position = std::min(removed.position, entries.size());
    entries.insert(entries.begin() + static_cast<std::ptrdiff_t>(position), std::move(removed.entry));
    return restoredId;
}

namespace {

bool listed(const std::vector<std::int64_t>& ids, std::int64_t id) {
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}

}  // namespace

std::vector<std::int64_t> move_entries(std::vector<Entry>& entries, const std::vector<std::int64_t>& ids,
                                       std::optional<std::int64_t> category, std::int64_t now) {
    std::vector<std::int64_t> changed;
    for (Entry& entry : entries) {
        if (listed(ids, entry.id) && entry.category_id != category) {
            entry.category_id = category;
            entry.updated_at = now;
            changed.push_back(entry.id);
        }
    }
    return changed;
}

std::vector<std::int64_t> set_favorites(std::vector<Entry>& entries, const std::vector<std::int64_t>& ids,
                                        bool favorite) {
    std::vector<std::int64_t> changed;
    for (Entry& entry : entries) {
        if (listed(ids, entry.id) && entry.favorite != favorite) {
            entry.favorite = favorite;
            changed.push_back(entry.id);
        }
    }
    return changed;
}

std::vector<RemovedEntry> remove_entries(std::vector<Entry>& entries, const std::vector<std::int64_t>& ids) {
    std::vector<RemovedEntry> removed;
    std::vector<Entry> kept;
    kept.reserve(entries.size());
    for (std::size_t i = 0; i < entries.size(); ++i) {
        if (listed(ids, entries[i].id)) {
            removed.push_back(RemovedEntry{std::move(entries[i]), i});  // position before any removal
        } else {
            kept.push_back(std::move(entries[i]));
        }
    }
    entries = std::move(kept);
    return removed;
}

std::vector<std::int64_t> restore_entries(std::vector<Entry>& entries, std::vector<RemovedEntry> removed) {
    // Lowest position first: each one then lands exactly where it was.
    std::sort(removed.begin(), removed.end(),
              [](const RemovedEntry& a, const RemovedEntry& b) { return a.position < b.position; });
    std::vector<std::int64_t> ids;
    for (RemovedEntry& one : removed) {
        ids.push_back(restore_entry(entries, std::move(one)));
    }
    return ids;
}

std::vector<std::string> usernames_in_use(const std::vector<Entry>& entries) {
    std::vector<std::pair<std::string, int>> found;  // first spelling, how many use it
    std::vector<std::string> keys;                   // lower case, same order
    for (const Entry& entry : entries) {
        if (trim(entry.username).empty()) {
            continue;
        }
        const std::string key = ascii_lower(entry.username);
        const auto at = std::find(keys.begin(), keys.end(), key);
        if (at == keys.end()) {
            keys.push_back(key);
            found.emplace_back(entry.username, 1);
        } else {
            ++found[static_cast<std::size_t>(at - keys.begin())].second;
        }
    }
    std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) {
        if (a.second != b.second) {
            return a.second > b.second;  // the most used first
        }
        return ascii_lower(a.first) < ascii_lower(b.first);
    });
    std::vector<std::string> names;
    names.reserve(found.size());
    for (auto& [name, uses] : found) {
        names.push_back(std::move(name));
    }
    return names;
}

}  // namespace vault::core
