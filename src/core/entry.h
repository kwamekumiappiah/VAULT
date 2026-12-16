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
// Until the crypto milestones (M15/M16) entries hold synthetic demo data only;
// secure handling of `password` (wiping, encryption at rest) is designed there.
struct Entry {
    std::int64_t id = 0;
    std::string title;
    std::string username;
    std::string password;
    std::string url;
    std::string notes;
    std::optional<std::int64_t> category_id;  // empty = no category (shown under All Items only)
    bool favorite = false;
    std::string subtitle;                     // short description, e.g. "Streaming service"
    std::vector<std::string> tags;
    std::int64_t created_at = 0;              // Unix time in seconds
    std::int64_t updated_at = 0;              // Unix time in seconds
    std::int64_t last_used_at = 0;            // Unix time of the last copy/reveal/open; 0 = never
};

// Everything in an unlocked vault.
struct VaultData {
    std::vector<Category> categories;
    std::vector<Entry> entries;
};

}  // namespace vault::core
