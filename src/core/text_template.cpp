#include "core/text_template.h"

#include <algorithm>
#include <cstddef>
#include <unordered_map>

namespace vault::core {

namespace {

bool is_name_char(char c) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
}

}  // namespace

TemplateResult fill_template(const std::string& text,
                             const std::vector<std::pair<std::string, std::string>>& values) {
    const std::unordered_map<std::string, std::string> lookup(values.begin(), values.end());

    TemplateResult result;
    result.text.reserve(text.size());

    std::size_t i = 0;
    while (i < text.size()) {
        if (text[i] != '@') {
            result.text += text[i];
            ++i;
            continue;
        }

        // Read the whole name after '@'.
        std::size_t end = i + 1;
        while (end < text.size() && is_name_char(text[end])) {
            ++end;
        }
        const std::string name = text.substr(i + 1, end - i - 1);

        if (name.empty()) {
            result.text += '@';  // a lone '@'
            ++i;
            continue;
        }

        if (const auto it = lookup.find(name); it != lookup.end()) {
            result.text += it->second;
        } else {
            result.text.append(text, i, end - i);  // leave it unchanged
            if (std::find(result.unknown.begin(), result.unknown.end(), name) == result.unknown.end()) {
                result.unknown.push_back(name);
            }
        }
        i = end;
    }
    return result;
}

}  // namespace vault::core
