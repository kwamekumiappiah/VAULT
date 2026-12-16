#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/entry.h"

namespace vault::core {

inline constexpr std::size_t kMaxCategoryNameLength = 32;  // characters, not bytes

// Why a category name can't be used (None = it can).
enum class NameProblem {
    None,
    Empty,      // nothing left after trimming spaces
    TooLong,    // more than kMaxCategoryNameLength characters
    NoLetters,  // only symbols, punctuation or emoji: a name needs at least one letter or number
    Duplicate,  // another category already has it (ignoring upper/lower case)
    Reserved,   // "All Items", "Favorites" or "Uncategorized": names of built-in sidebar rows
};

// The name as it will be stored: spaces and tabs at both ends removed, and a first
// letter a-z made a capital ("travel" -> "Travel").
[[nodiscard]] std::string clean_category_name(const std::string& name);

// Checks a proposed name. `ignore_id` is the category being renamed, so keeping
// its own name (or changing only its case) is not reported as a duplicate.
[[nodiscard]] NameProblem validate_category_name(const std::string& name,
                                                 const std::vector<Category>& categories,
                                                 std::optional<std::int64_t> ignore_id = std::nullopt);

// Adds a category with the next free id and returns that id. The name is cleaned.
// Call validate_category_name() first; this does not check it again.
std::int64_t add_category(std::vector<Category>& categories, const std::string& name, const std::string& icon);

// Changes a category's name (cleaned) and icon. Returns false if no category has `id`.
bool rename_category(std::vector<Category>& categories, std::int64_t id,
                     const std::string& name, const std::string& icon);

// Removes a category. Its entries are NOT deleted: they stay in the vault without a
// category. Returns how many entries that affected (0 if no category has `id`).
std::size_t delete_category(std::vector<Category>& categories, std::vector<Entry>& entries, std::int64_t id);

// Removes a category AND every entry in it, permanently. The other entries keep their order.
// Returns how many entries were deleted (0, and nothing changes, if no category has `id`).
// (Until real storage, M14-M16, entries live only in memory; secure wiping comes with M16.)
std::size_t delete_category_and_entries(std::vector<Category>& categories, std::vector<Entry>& entries,
                                        std::int64_t id);

// Moves a category to `new_position` (0 = first) in the list's order, which is the order the
// sidebar shows. The others keep their order. A position past the end means "last". Entries
// are untouched: they refer to their category by id, not by position.
// Returns false (and changes nothing) if no category has `id`.
bool move_category(std::vector<Category>& categories, std::int64_t id, std::size_t new_position);

}  // namespace vault::core
