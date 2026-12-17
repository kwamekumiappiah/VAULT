#include "core/categories.h"

#include <algorithm>

#include "core/text_rules.h"

namespace vault::core {

std::string clean_category_name(const std::string& name) {
    const auto first = name.find_first_not_of(" \t");
    if (first == std::string::npos) {
        return {};
    }
    const auto last = name.find_last_not_of(" \t");
    std::string cleaned = name.substr(first, last - first + 1);
    // Category names start with a capital letter: "travel" -> "Travel".
    // Only a-z is changed here; the dialog also capitalises other letters (é -> É) as you type.
    if (cleaned[0] >= 'a' && cleaned[0] <= 'z') {
        cleaned[0] = static_cast<char>(cleaned[0] - 'a' + 'A');
    }
    return cleaned;
}

NameProblem validate_category_name(const std::string& name, const std::vector<Category>& categories,
                                   std::optional<std::int64_t> ignore_id) {
    const std::string cleaned = clean_category_name(name);
    if (cleaned.empty()) {
        return NameProblem::Empty;
    }
    if (utf8_length(cleaned) > kMaxCategoryNameLength) {
        return NameProblem::TooLong;
    }
    if (!has_letter_or_digit(cleaned)) {
        return NameProblem::NoLetters;
    }
    const std::string key = ascii_lower(cleaned);
    // "All Credentials" is the sidebar's name; "All Items" was, and stays reserved too.
    if (key == "all credentials" || key == "all items" || key == "favorites" || key == "uncategorized") {
        return NameProblem::Reserved;
    }
    for (const Category& category : categories) {
        if (ignore_id && category.id == *ignore_id) {
            continue;
        }
        if (ascii_lower(category.name) == key) {
            return NameProblem::Duplicate;
        }
    }
    return NameProblem::None;
}

std::int64_t add_category(std::vector<Category>& categories, const std::string& name, const std::string& icon) {
    std::int64_t next_id = 1;
    for (const Category& category : categories) {
        next_id = std::max(next_id, category.id + 1);
    }
    categories.push_back(Category{next_id, clean_category_name(name), icon});
    return next_id;
}

bool rename_category(std::vector<Category>& categories, std::int64_t id,
                     const std::string& name, const std::string& icon) {
    for (Category& category : categories) {
        if (category.id == id) {
            category.name = clean_category_name(name);
            category.icon = icon;
            return true;
        }
    }
    return false;
}

std::size_t delete_category(std::vector<Category>& categories, std::vector<Entry>& entries, std::int64_t id) {
    const auto it = std::find_if(categories.begin(), categories.end(),
                                 [id](const Category& category) { return category.id == id; });
    if (it == categories.end()) {
        return 0;
    }
    categories.erase(it);

    std::size_t affected = 0;
    for (Entry& entry : entries) {
        if (entry.category_id == id) {
            entry.category_id.reset();  // the entry stays, just without a category
            ++affected;
        }
    }
    return affected;
}

std::size_t delete_category_and_entries(std::vector<Category>& categories, std::vector<Entry>& entries,
                                        std::int64_t id) {
    const auto it = std::find_if(categories.begin(), categories.end(),
                                 [id](const Category& category) { return category.id == id; });
    if (it == categories.end()) {
        return 0;
    }
    categories.erase(it);
    const auto before = entries.size();
    entries.erase(std::remove_if(entries.begin(), entries.end(),
                                 [id](const Entry& entry) { return entry.category_id == id; }),
                  entries.end());  // remove_if keeps the others in their order
    return before - entries.size();
}

bool move_category(std::vector<Category>& categories, std::int64_t id, std::size_t new_position) {
    const auto it = std::find_if(categories.begin(), categories.end(),
                                 [id](const Category& category) { return category.id == id; });
    if (it == categories.end()) {
        return false;
    }
    const auto from = static_cast<std::size_t>(it - categories.begin());
    const std::size_t to = std::min(new_position, categories.size() - 1);
    const auto first = categories.begin();
    // std::rotate(begin, middle, end) shifts [begin, end) so that `middle` becomes the first
    // element: here it slides the one category along and moves the ones in between by one.
    if (to < from) {
        std::rotate(first + static_cast<std::ptrdiff_t>(to), first + static_cast<std::ptrdiff_t>(from),
                    first + static_cast<std::ptrdiff_t>(from) + 1);
    } else if (to > from) {
        std::rotate(first + static_cast<std::ptrdiff_t>(from), first + static_cast<std::ptrdiff_t>(from) + 1,
                    first + static_cast<std::ptrdiff_t>(to) + 1);
    }
    return true;
}

}  // namespace vault::core
