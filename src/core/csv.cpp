#include "core/csv.h"

#include <algorithm>

#include "core/password_generator.h"  // wipe_secret

namespace vault::core::csv {

namespace {

struct Cursor {
    std::string_view text;
    std::size_t at = 0;
    std::size_t line = 1;
};

// Reads the field starting at `c.at`. Its value's length goes in `size`; if `out` is given, the
// value is also appended to it (the caller reserved `size` first, so it never reallocates: a
// reallocation would leave an unwiped copy of a password behind). `ends_row`: the field was the
// last of its row. `quoted`: it was written in quotes (so "" isn't a blank line).
ParseError read_field(Cursor& c, std::string* out, std::size_t& size, bool& ends_row, bool& quoted) {
    const std::string_view text = c.text;
    const std::size_t n = text.size();
    size = 0;
    quoted = c.at < n && text[c.at] == '"';
    if (quoted) {
        const std::size_t opened_on = c.line;
        ++c.at;
        for (;;) {
            if (c.at >= n) {
                c.line = opened_on;
                return ParseError::UnclosedQuote;
            }
            const char ch = text[c.at];
            if (ch == '"') {
                if (c.at + 1 < n && text[c.at + 1] == '"') {  // "" inside quotes: one quote
                    if (out != nullptr) {
                        out->push_back('"');
                    }
                    ++size;
                    c.at += 2;
                    continue;
                }
                ++c.at;  // the closing quote
                break;
            }
            if (ch == '\n') {
                ++c.line;
            }
            if (out != nullptr) {
                out->push_back(ch);
            }
            ++size;
            ++c.at;
        }
        if (c.at < n && text[c.at] != ',' && text[c.at] != '\r' && text[c.at] != '\n') {
            return ParseError::StrayQuote;  // "abc"def
        }
    } else {
        // Unquoted: up to the next comma or line end. A quote in here is kept as it is (some
        // exporters write them unescaped; reading them literally loses nothing).
        while (c.at < n && text[c.at] != ',' && text[c.at] != '\r' && text[c.at] != '\n') {
            if (out != nullptr) {
                out->push_back(text[c.at]);
            }
            ++size;
            ++c.at;
        }
    }
    ends_row = true;
    if (c.at >= n) {
        return ParseError::None;
    }
    if (text[c.at] == ',') {
        ++c.at;
        ends_row = false;
        return ParseError::None;
    }
    // A line end: \r\n, \n, or a lone \r.
    if (text[c.at] == '\r') {
        ++c.at;
        if (c.at < n && text[c.at] == '\n') {
            ++c.at;
        }
    } else {
        ++c.at;
    }
    ++c.line;
    return ParseError::None;
}

// Goes through every row. Pass 1 (`rows` null) only counts, so that pass 2 can reserve every
// vector and string at its final size before filling it.
ParseResult walk(std::string_view text, std::vector<Row>* rows, std::vector<std::size_t>& field_counts,
                 std::size_t max_rows) {
    Cursor c{text, 0, 1};
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF) {
        c.at = 3;  // the UTF-8 byte order mark
    }
    std::size_t row_index = 0;
    while (c.at < text.size()) {
        const std::size_t row_line = c.line;
        Row* row = nullptr;
        if (rows != nullptr) {
            rows->emplace_back();
            row = &rows->back();
            row->reserve(field_counts[row_index]);
        }
        std::size_t fields = 0;
        bool blank = false;
        for (;;) {
            Cursor before = c;
            std::size_t size = 0;
            bool ends_row = false;
            bool quoted = false;
            if (const ParseError error = read_field(c, nullptr, size, ends_row, quoted); error != ParseError::None) {
                return {error, c.line};
            }
            ++fields;
            if (fields > kMaxFields) {
                return {ParseError::TooManyFields, row_line};
            }
            if (row != nullptr) {
                std::string value;
                value.reserve(size);
                c = before;
                static_cast<void>(read_field(c, &value, size, ends_row, quoted));  // the same field again
                row->push_back(std::move(value));
            }
            if (ends_row) {
                blank = fields == 1 && size == 0 && !quoted;
                break;
            }
        }
        if (blank) {
            if (rows != nullptr) {
                rows->pop_back();
            }
            continue;
        }
        if (rows == nullptr) {
            if (row_index >= max_rows) {
                return {ParseError::TooManyRows, row_line};
            }
            field_counts.push_back(fields);
        }
        ++row_index;
    }
    return {};
}

}  // namespace

ParseResult parse(std::string_view text, std::vector<Row>& rows, std::size_t max_rows) {
    wipe_rows(rows);
    std::vector<std::size_t> field_counts;
    if (ParseResult counted = walk(text, nullptr, field_counts, max_rows); counted.error != ParseError::None) {
        return counted;
    }
    rows.reserve(field_counts.size() + 1);  // + 1: a blank line's row is added, then taken off
    return walk(text, &rows, field_counts, max_rows);
}

std::string field(std::string_view value) {
    if (value.find_first_of(",\"\r\n") == std::string_view::npos) {
        return std::string(value);
    }
    std::string quoted;
    quoted.reserve(value.size() + 2 + static_cast<std::size_t>(std::count(value.begin(), value.end(), '"')));
    quoted.push_back('"');
    for (const char ch : value) {
        if (ch == '"') {
            quoted.push_back('"');
        }
        quoted.push_back(ch);
    }
    quoted.push_back('"');
    return quoted;
}

void append_row(std::string& out, const std::vector<std::string_view>& fields) {
    bool first = true;
    for (const std::string_view value : fields) {
        if (!first) {
            out.push_back(',');
        }
        first = false;
        std::string one = field(value);
        out += one;
        wipe_secret(one);  // it may be a password
    }
    out += "\r\n";
}

void wipe_rows(std::vector<Row>& rows) {
    for (Row& row : rows) {
        for (std::string& value : row) {
            wipe_secret(value);
        }
    }
    rows.clear();
}

}  // namespace vault::core::csv
