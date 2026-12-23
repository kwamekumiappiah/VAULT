// Recovery codes (R6): making, showing and reading back the code. All codes here are random or
// made up for the test.
#include <set>
#include <string>

#include "check.h"
#include "core/init.h"
#include "core/recovery_code.h"

using namespace vault::core;
using namespace vault::core::recovery;

namespace {

std::string text_of(const SecretBytes& bytes) {
    return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}

bool in_alphabet(char c) {
    const std::string alphabet = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
    return alphabet.find(c) != std::string::npos;
}

}  // namespace

int main() {
    CHECK(initialize());

    // --- generate_code: 32 characters from the alphabet, different every time ---
    {
        std::set<std::string> seen;
        bool all_valid = true;
        for (int i = 0; i < 200; ++i) {
            SecretBytes code;
            CHECK(generate_code(code));
            CHECK(code.size() == kCodeChars);
            const std::string text = text_of(code);
            for (const char c : text) {
                all_valid = all_valid && in_alphabet(c);
            }
            seen.insert(text);
        }
        CHECK(all_valid);
        CHECK(seen.size() == 200);

        // Every symbol turns up: the bits are spread over the whole alphabet.
        std::set<char> symbols;
        for (const std::string& code : seen) {
            symbols.insert(code.begin(), code.end());
        }
        CHECK(symbols.size() == 32);
    }

    // --- format_code: 8 groups of 4 ---
    {
        SecretBytes code;
        CHECK(parse_code("0123456789ABCDEFGHJKMNPQRSTVWXYZ", code) == ParseResult::Ok);
        const SecretBytes shown = format_code(code);
        CHECK(text_of(shown) == "0123-4567-89AB-CDEF-GHJK-MNPQ-RSTV-WXYZ");
        CHECK(shown.size() == kDisplayChars);

        CHECK(format_code(SecretBytes()).empty());
        SecretBytes lower(kCodeChars);
        for (std::size_t i = 0; i < lower.size(); ++i) {
            lower.data()[i] = 'a';  // not canonical
        }
        CHECK(format_code(lower).empty());
    }

    // --- parse_code: forgiving with what people type ---
    {
        const std::string canonical = "K7QM3XRTA2B4C6D8E9FGHJKMNPQRSTVW";
        SecretBytes code;
        CHECK(parse_code(canonical, code) == ParseResult::Ok);
        CHECK(text_of(code) == canonical);

        // Dashes, spaces, lower case, line breaks: the same code.
        CHECK(parse_code("k7qm-3xrt-a2b4-c6d8-e9fg-hjkm-npqr-stvw", code) == ParseResult::Ok);
        CHECK(text_of(code) == canonical);
        CHECK(parse_code("  K7QM 3XRT\tA2B4 C6D8\r\nE9FG HJKM NPQR STVW  ", code) == ParseResult::Ok);
        CHECK(text_of(code) == canonical);

        // O reads as 0, I and L as 1.
        CHECK(parse_code("OOOO-IIII-LLLL-oooo-iiii-llll-0000-1111", code) == ParseResult::Ok);
        CHECK(text_of(code) == "00001111111100001111111100001111");

        // Formatting and reading back give the same code.
        SecretBytes fresh;
        CHECK(generate_code(fresh));
        const SecretBytes shown = format_code(fresh);
        CHECK(parse_code(text_of(shown), code) == ParseResult::Ok);
        CHECK(text_of(code) == text_of(fresh));
    }

    // --- parse_code: what it refuses ---
    {
        SecretBytes code;
        CHECK(parse_code("", code) == ParseResult::Empty);
        CHECK(parse_code(" - - ", code) == ParseResult::Empty);
        CHECK(parse_code("K7QM-3XRT", code) == ParseResult::TooShort);
        CHECK(code.empty());
        CHECK(parse_code("K7QM3XRTA2B4C6D8E9FGHJKMNPQRSTVWX", code) == ParseResult::TooLong);  // 33
        CHECK(parse_code(std::string(kMaxTypedChars + 1, ' '), code) == ParseResult::TooLong);
        CHECK(parse_code("K7QM3XRTA2B4C6D8E9FGHJKMNPQRSTVU", code) == ParseResult::BadCharacter);  // U
        CHECK(parse_code("K7QM3XRTA2B4C6D8E9FGHJKMNPQRST!W", code) == ParseResult::BadCharacter);
        CHECK(parse_code("K7QM3XRTA2B4C6D8E9FGHJKMNPQRST\xC3\xA9", code) == ParseResult::BadCharacter);  // é
        CHECK(code.empty());
    }

    return vault::test::result();
}
