#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "core/text_template.h"

using vault::core::fill_template;

int main() {
    const std::vector<std::pair<std::string, std::string>> values = {
        {"x", "1"},
        {"bg", "SHORT"},
        {"bg-main", "#050B14"},
        {"color-primary", "#0865F5"},
    };

    // Basic replacement, text around it untouched.
    CHECK(fill_template("a @x b", values).text == "a 1 b");

    // The whole name is read, so a short name never matches inside a longer one.
    CHECK(fill_template("@bg-main;@bg;", values).text == "#050B14;SHORT;");

    // Typical stylesheet use.
    CHECK(fill_template("QWidget { color: @color-primary; }", values).text
          == "QWidget { color: #0865F5; }");

    // Placeholders right next to each other, or ended by other characters.
    CHECK(fill_template("@x@x", values).text == "11");
    CHECK(fill_template("(@x)", values).text == "(1)");
    CHECK(fill_template("@xY", values).text == "1Y");  // capitals are not part of a name

    // Unknown placeholders stay in the text and are reported once each.
    {
        const auto result = fill_template("@nope and @nope and @x", values);
        CHECK(result.text == "@nope and @nope and 1");
        CHECK(result.unknown.size() == 1);
        CHECK(!result.unknown.empty() && result.unknown.front() == "nope");
    }

    // A lone '@' is kept and not reported.
    {
        const auto result = fill_template("mail @ home", values);
        CHECK(result.text == "mail @ home");
        CHECK(result.unknown.empty());
    }

    // No placeholders at all: text comes back unchanged.
    CHECK(fill_template("", values).text.empty());
    CHECK(fill_template("plain text", values).text == "plain text");

    return vault::test::result();
}
