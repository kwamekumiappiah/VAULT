#pragma once

#include <cstddef>
#include <string>

namespace vault::core {

// Plain facts about a password typed into the editor: its length and which kinds of character
// it has. No score: judging a password a person made up (dictionary words, "Password123",
// keyboard runs) is M10's job, which adds a score beside these facts.
// Nothing of the password is kept in the result.
struct PasswordBasics {
    std::size_t length = 0;  // characters, not bytes ("ñandú" is 5)
    bool uppercase = false;  // A-Z
    bool lowercase = false;  // a-z
    bool digits = false;     // 0-9
    bool symbols = false;    // anything else: punctuation, spaces, letters of other alphabets
};

[[nodiscard]] PasswordBasics password_basics(const std::string& password);

// A rough strength for a typed password, in bits: length x log2(size of the character pool its
// kinds of character come from: 26 uppercase, 26 lowercase, 10 digits, 33 symbols). It treats every
// character as random, so it is too kind to "Password123"; M10 adds pattern checks on top.
[[nodiscard]] double estimated_entropy_bits(const PasswordBasics& basics);

}  // namespace vault::core
