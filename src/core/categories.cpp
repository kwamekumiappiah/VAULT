#include "core/categories.h"

#include <algorithm>
#include <cctype>

namespace vault::core {

namespace {

std::string lower(std::string text) {
    for (char& c : text) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return text;
}

// Number of characters in UTF-8 text: count every byte that is not a continuation byte
// (continuation bytes look like 10xxxxxx), so "Café" counts as 4, not 5.
std::size_t utf8_length(const std::string& text) {
    std::size_t count = 0;
    for (const char c : text) {
        if ((static_cast<unsigned char>(c) & 0xC0) != 0x80) {
            ++count;
        }
    }
    return count;
}

// True if the UTF-8 text has at least one letter or digit. A-Z, a-z and 0-9 count, and so do
// letters of other alphabets (é, ß, Ж, 日...). Punctuation, symbols, arrows, shapes and emoji
// don't. (Plain C++ has no Unicode letter table, so the blocks where symbols live are left out.)
bool has_letter_or_digit(const std::string& text) {
    std::size_t i = 0;
    while (i < text.size()) {
        const auto byte = static_cast<unsigned char>(text[i]);
        // Decode one character: its first byte says how many bytes it uses.
        char32_t code = 0;
        std::size_t length = 1;
        if (byte < 0x80) {
            code = byte;
        } else if ((byte & 0xE0) == 0xC0) {
            code = byte & 0x1F;
            length = 2;
        } else if ((byte & 0xF0) == 0xE0) {
            code = byte & 0x0F;
            length = 3;
        } else if ((byte & 0xF8) == 0xF0) {
            code = byte & 0x07;
            length = 4;
        }
        for (std::size_t k = 1; k < length && i + k < text.size(); ++k) {
            code = (code << 6) | (static_cast<unsigned char>(text[i + k]) & 0x3F);
        }
        i += length;

        if (code < 0x80) {
            if (std::isalnum(static_cast<int>(code)) != 0) {
                return true;
            }
            continue;
        }
        const bool symbol =
            code < 0xC0                               // Latin-1 punctuation and signs (¡ © « ° ...)
            || code == 0xD7 || code == 0xF7           // × ÷
            || (code >= 0x0300 && code <= 0x036F)     // accents on their own
            || (code >= 0x2000 && code <= 0x2BFF)     // punctuation, currency, arrows, maths, shapes, dingbats
            || (code >= 0x2E00 && code <= 0x2E7F)     // more punctuation
            || (code >= 0x3000 && code <= 0x303F)     // CJK punctuation
            || (code >= 0xE000 && code <= 0xF8FF)     // private use
            || (code >= 0xFE00 && code <= 0xFE0F)     // emoji variation selectors
            || (code >= 0xFE30 && code <= 0xFE4F)     // CJK compatibility forms
            || (code >= 0xFF00 && code <= 0xFF0F)     // full-width punctuation
            || (code >= 0xFF1A && code <= 0xFF20) || (code >= 0xFF3B && code <= 0xFF40)
            || (code >= 0xFF5B && code <= 0xFF65)
            || (code >= 0x1F000 && code <= 0x1FAFF)   // emoji and pictographs
            || code >= 0xE0000;                       // tags and other invisible characters
        if (!symbol) {
            return true;
        }
    }
    return false;
}

}  // namespace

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
    const std::string key = lower(cleaned);
    if (key == "all items" || key == "favorites" || key == "uncategorized") {
        return NameProblem::Reserved;
    }
    for (const Category& category : categories) {
        if (ignore_id && category.id == *ignore_id) {
            continue;
        }
        if (lower(category.name) == key) {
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
