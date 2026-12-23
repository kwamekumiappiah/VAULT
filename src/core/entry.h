#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace vault::core {

// A user-defined category such as "Personal", "Work" or "Finance".
struct Category {
    std::int64_t id = 0;
    std::string name;
    std::string icon = "folder";  // name of a Lucide icon in resources/icons/
};

// One saved credential.
//
// M16: a credential's password no longer lives in the in-memory list. The list (and search,
// filters, statistics) only needs to know *whether* there is one: `has_password`. The password
// itself stays encrypted in the vault file and is decrypted one at a time, only when needed
// (VaultSession::password_of), into memory that wipes itself.
struct Entry {
    std::int64_t id = 0;
    std::string title;
    std::string username;
    bool has_password = false;  // a password is stored for this credential
    std::string url;
    std::string notes;
    std::optional<std::int64_t> category_id;  // empty = no category (shown under All Items only)
    bool favorite = false;
    std::string subtitle;                     // short description, e.g. "Streaming service"
    std::vector<std::string> tags;
    std::int64_t created_at = 0;              // Unix time in seconds
    std::int64_t updated_at = 0;              // Unix time in seconds
    std::int64_t last_used_at = 0;            // Unix time of the last copy/reveal/open; 0 = never
    // R4: when the password itself was last set or changed (not any edit). 0 = not known (a
    // credential saved before R4): use created_at instead, see password_date() below.
    std::int64_t password_changed_at = 0;
};

// Older than this, a password counts as old (365 days).
inline constexpr std::int64_t kOldPasswordSeconds = 365LL * 24 * 60 * 60;

// When the password was last set: password_changed_at, or created_at for credentials saved
// before VAULT kept that date.
[[nodiscard]] inline std::int64_t password_date(const Entry& entry) {
    return entry.password_changed_at != 0 ? entry.password_changed_at : entry.created_at;
}

// True if the entry has a password that was set kOldPasswordSeconds or more before `now` (Unix
// time). The Security Center's "old" (core/vault_audit.h) and the search's is:old both use it.
[[nodiscard]] inline bool password_is_old(const Entry& entry, std::int64_t now) {
    return entry.has_password && now - password_date(entry) >= kOldPasswordSeconds;
}

// Everything in an unlocked vault.
struct VaultData {
    std::vector<Category> categories;
    std::vector<Entry> entries;
};

}  // namespace vault::core
