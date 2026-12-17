#include "core/text_rules.h"

#include <cctype>

namespace vault::core {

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

std::string trim(const std::string& text) {
    const auto first = text.find_first_not_of(" \t");
    if (first == std::string::npos) {
        return {};
    }
    const auto last = text.find_last_not_of(" \t");
    return text.substr(first, last - first + 1);
}

std::string ascii_lower(std::string text) {
    for (char& c : text) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return text;
}

}  // namespace vault::core
