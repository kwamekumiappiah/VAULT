#include "core/recovery_code.h"

#include <sodium.h>

#include <array>
#include <cstdint>
#include <utility>

namespace vault::core::recovery {

static_assert(kCodeBytes * 8 == kCodeChars * 5, "the code must be a whole number of base32 characters");
static_assert(kCodeChars % kGroupSize == 0);

namespace {

constexpr std::array<char, 32> kAlphabet = {'0', '1', '2', '3', '4', '5', '6', '7', '8', '9', 'A',
                                            'B', 'C', 'D', 'E', 'F', 'G', 'H', 'J', 'K', 'M', 'N',
                                            'P', 'Q', 'R', 'S', 'T', 'V', 'W', 'X', 'Y', 'Z'};

// The canonical character for a typed one (upper case, O -> 0, I/L -> 1), or 0 if it isn't one.
char canonical(char c) {
    if (c >= 'a' && c <= 'z') {
        c = static_cast<char>(c - 'a' + 'A');
    }
    if (c == 'O') {
        return '0';
    }
    if (c == 'I' || c == 'L') {
        return '1';
    }
    for (const char symbol : kAlphabet) {
        if (symbol == c) {
            return c;
        }
    }
    return 0;
}

bool ignored(char c) { return c == ' ' || c == '-' || c == '\t' || c == '\r' || c == '\n'; }

bool is_canonical(const SecretBytes& code) {
    if (code.size() != kCodeChars) {
        return false;
    }
    for (std::size_t i = 0; i < code.size(); ++i) {
        const char c = static_cast<char>(code.data()[i]);
        if (c == 0 || canonical(c) != c) {
            return false;
        }
    }
    return true;
}

}  // namespace

bool generate_code(SecretBytes& out) {
    out.clear();
    if (sodium_init() < 0) {
        return false;
    }
    std::array<unsigned char, kCodeBytes> random{};
    randombytes_buf(random.data(), random.size());

    SecretBytes code(kCodeChars);
    // Read the bytes as one long string of bits, 5 at a time, most significant first.
    std::uint32_t buffer = 0;
    int bits = 0;
    std::size_t at = 0;
    for (const unsigned char byte : random) {
        buffer = (buffer << 8) | byte;
        bits += 8;
        while (bits >= 5) {
            bits -= 5;
            code.data()[at++] = static_cast<unsigned char>(kAlphabet[(buffer >> bits) & 0x1F]);
        }
    }
    sodium_memzero(random.data(), random.size());
    sodium_memzero(&buffer, sizeof buffer);
    out = std::move(code);
    return true;
}

SecretBytes format_code(const SecretBytes& canonical_code) {
    if (!is_canonical(canonical_code)) {
        return SecretBytes();
    }
    SecretBytes shown(kDisplayChars);
    std::size_t at = 0;
    for (std::size_t i = 0; i < kCodeChars; ++i) {
        if (i > 0 && i % kGroupSize == 0) {
            shown.data()[at++] = '-';
        }
        shown.data()[at++] = canonical_code.data()[i];
    }
    return shown;
}

ParseResult parse_code(std::string_view typed, SecretBytes& out) {
    out.clear();
    if (typed.size() > kMaxTypedChars) {
        return ParseResult::TooLong;
    }
    // Sized once, never grown: the secret is only ever written into memory that wipes itself.
    SecretBytes code(kCodeChars);
    std::size_t count = 0;
    for (const char c : typed) {
        if (ignored(c)) {
            continue;
        }
        const char symbol = canonical(c);
        if (symbol == 0) {
            return ParseResult::BadCharacter;  // `code` wipes itself
        }
        if (count == kCodeChars) {
            return ParseResult::TooLong;
        }
        code.data()[count++] = static_cast<unsigned char>(symbol);
    }
    if (count == 0) {
        return ParseResult::Empty;
    }
    if (count < kCodeChars) {
        return ParseResult::TooShort;
    }
    out = std::move(code);
    return ParseResult::Ok;
}

}  // namespace vault::core::recovery
