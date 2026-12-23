#pragma once

// CSV ("comma-separated values"), the format password managers export to and import from (B2).
//
// The rules (RFC 4180, as Excel, Chrome, Bitwarden and the others write it):
//   - one record per line; fields separated by commas;
//   - a field with a comma, a double quote or a line break in it is put in double quotes, and a
//     double quote inside such a field is written twice: "He said ""hi""";
//   - lines end in \r\n or \n (both are read; \r\n is written);
//   - a UTF-8 file may start with the "byte order mark" EF BB BF, which is skipped.
// Plain C++ with no Qt, so it is tested on its own (tests/test_csv.cpp).

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace vault::core::csv {

using Row = std::vector<std::string>;

enum class ParseError {
    None,
    UnclosedQuote,  // a quoted field runs to the end of the file
    StrayQuote,     // a quote in the middle of an unquoted field, or text after a closing quote
    TooManyRows,    // more than `max_rows`
    TooManyFields,  // a row with more than kMaxFields fields
};

inline constexpr std::size_t kMaxFields = 64;  // no manager writes more columns than this

struct ParseResult {
    ParseError error = ParseError::None;
    std::size_t line = 0;  // the line (counted from 1) where the error is
};

// Reads `text` into rows. Blank lines are skipped. Stops at the first error (rows read so far
// stay in `rows`). `rows` may end up holding passwords: the caller wipes them (wipe_rows).
[[nodiscard]] ParseResult parse(std::string_view text, std::vector<Row>& rows, std::size_t max_rows);

// One field, quoted if it needs to be.
[[nodiscard]] std::string field(std::string_view value);
// A whole row, fields joined by commas, ending in \r\n, appended to `out`.
void append_row(std::string& out, const std::vector<std::string_view>& fields);

// Overwrites every field's bytes with zeros, then empties `rows` (they may hold passwords).
void wipe_rows(std::vector<Row>& rows);

}  // namespace vault::core::csv
