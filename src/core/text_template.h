#pragma once

#include <string>
#include <utility>
#include <vector>

namespace vault::core {

struct TemplateResult {
    std::string text;                  // the filled-in text
    std::vector<std::string> unknown;  // placeholder names that had no value (each listed once)
};

// Replaces "@name" placeholders with their values. A name is the longest run of
// lowercase letters, digits and '-' after the '@', so "@bg-main" is always read as
// the whole name "bg-main" and never as "@bg" followed by "-main".
// Unknown placeholders are left in the text unchanged and reported in `unknown`.
// A lone '@' (not followed by a name character) is kept as-is.
TemplateResult fill_template(const std::string& text,
                             const std::vector<std::pair<std::string, std::string>>& values);

}  // namespace vault::core
