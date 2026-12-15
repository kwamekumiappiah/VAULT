#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace vault::core {

// A user-defined category such as "Personal", "Work" or "Finance".
struct Category {
    std::int64_t id = 0;
    std::string name;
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
    std::optional<std::int64_t> category_id;  // empty = no category (shown under All items only)
};

}  // namespace vault::core
