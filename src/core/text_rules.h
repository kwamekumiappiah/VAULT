#pragma once

#include <string>

namespace vault::core {

// Small rules for text the user types (category names, item titles, tags), shared so they
// all behave the same.

// Number of characters in UTF-8 text (not bytes): "Café" is 4.
[[nodiscard]] std::size_t utf8_length(const std::string& text);

// True if the text has at least one letter or digit: A-Z, a-z, 0-9, or a letter of another
// alphabet (é, ß, Ж, 日...). Punctuation, symbols, arrows, shapes and emoji alone don't count.
[[nodiscard]] bool has_letter_or_digit(const std::string& text);

// The text without spaces and tabs at both ends.
[[nodiscard]] std::string trim(const std::string& text);

// Lower case for A-Z only (enough for comparing names without caring about case).
[[nodiscard]] std::string ascii_lower(std::string text);

}  // namespace vault::core
