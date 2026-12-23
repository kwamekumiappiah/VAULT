#pragma once

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace vault::core {

// The Ctrl+K palette's search over everything that isn't a credential (S2): settings, pages,
// actions, security lists, tags. Credentials use core/search.h; this uses the same word rules.

struct Command {
    std::string name;      // what the palette shows ("Clear copied passwords after")
    std::string detail;    // where it is or what it does ("Security & Privacy"); searched too
    std::string keywords;  // other words people may type ("clipboard copy timeout"); never shown
};

struct CommandMatch {
    std::size_t index = 0;  // in the commands given
    int score = 0;          // lower is better
    std::vector<std::pair<std::size_t, std::size_t>> marks;  // byte ranges to mark in `name`
};

// The commands holding every word of `typed` (split at spaces; capitals and accents ignored;
// a small typo allowed) in their name, keywords or detail, best first. A word found in the
// name counts more than in the keywords, and those more than in the detail; within each, a
// whole or starting match more than one inside a word or a near miss. Equal ones keep their
// order. Nothing for an empty `typed`.
[[nodiscard]] std::vector<CommandMatch> search_commands(const std::vector<Command>& commands,
                                                        const std::string& typed);

}  // namespace vault::core
