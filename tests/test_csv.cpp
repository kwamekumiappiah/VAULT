// CSV reading and writing (B2): core::csv. All data is synthetic.
#include <string>
#include <vector>

#include "check.h"
#include "core/csv.h"

using namespace vault::core;

namespace {

bool rows_are(const std::vector<csv::Row>& rows, const std::vector<csv::Row>& expected) { return rows == expected; }

}  // namespace

int main() {
    std::vector<csv::Row> rows;

    // Plain fields, \n and \r\n line ends, a last line without a line end.
    CHECK(csv::parse("a,b,c\n1,2,3\r\nx,y,z", rows, 100).error == csv::ParseError::None);
    CHECK(rows_are(rows, {{"a", "b", "c"}, {"1", "2", "3"}, {"x", "y", "z"}}));

    // Quotes: commas, doubled quotes and line breaks inside; empty fields; a trailing comma.
    CHECK(csv::parse("\"Demo, Inc\",\"say \"\"hi\"\"\",\"two\nlines\"\n,,\n\"\",x,\n", rows, 100).error ==
          csv::ParseError::None);
    CHECK(rows_are(rows, {{"Demo, Inc", "say \"hi\"", "two\nlines"}, {"", "", ""}, {"", "x", ""}}));

    // The UTF-8 byte order mark is skipped; blank lines are skipped; "" alone is not blank.
    CHECK(csv::parse("\xEF\xBB\xBFname,url\n\n\r\nDemo,https://demo.example.com\n\"\"\n", rows, 100).error ==
          csv::ParseError::None);
    CHECK(rows_are(rows, {{"name", "url"}, {"Demo", "https://demo.example.com"}, {""}}));

    // A lone \r ends a line too; a quote inside an unquoted field is kept as it is.
    CHECK(csv::parse("a\rb\"c\n", rows, 100).error == csv::ParseError::None);
    CHECK(rows_are(rows, {{"a"}, {"b\"c"}}));

    // Errors, with the line they are on.
    csv::ParseResult r = csv::parse("a,b\n\"never closed,c\nd", rows, 100);
    CHECK(r.error == csv::ParseError::UnclosedQuote && r.line == 2);
    r = csv::parse("a\n\"x\"y,z\n", rows, 100);
    CHECK(r.error == csv::ParseError::StrayQuote && r.line == 2);
    r = csv::parse("1\n2\n3\n", rows, 2);
    CHECK(r.error == csv::ParseError::TooManyRows && r.line == 3);
    r = csv::parse(std::string(csv::kMaxFields, ','), rows, 10);  // 65 fields
    CHECK(r.error == csv::ParseError::TooManyFields && r.line == 1);
    CHECK(csv::parse(std::string(csv::kMaxFields - 1, ','), rows, 10).error == csv::ParseError::None);

    // Nothing at all: no rows.
    CHECK(csv::parse("", rows, 10).error == csv::ParseError::None && rows.empty());

    // Writing: quoted only when needed, quotes doubled; and it reads back the same.
    CHECK(csv::field("plain") == "plain");
    CHECK(csv::field("a,b") == "\"a,b\"");
    CHECK(csv::field("say \"hi\"") == "\"say \"\"hi\"\"\"");
    CHECK(csv::field("two\nlines") == "\"two\nlines\"");
    CHECK(csv::field("") == "");
    std::string out;
    csv::append_row(out, {"Demo, Inc", "synthetic \"pw\",1", "", "line1\r\nline2"});
    CHECK(out == "\"Demo, Inc\",\"synthetic \"\"pw\"\",1\",,\"line1\r\nline2\"\r\n");
    CHECK(csv::parse(out, rows, 10).error == csv::ParseError::None);
    CHECK(rows_are(rows, {{"Demo, Inc", "synthetic \"pw\",1", "", "line1\r\nline2"}}));

    csv::wipe_rows(rows);
    CHECK(rows.empty());
    return vault::test::result();
}
