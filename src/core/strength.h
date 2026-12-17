#pragma once

#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "core/password_generator.h"  // Strength (the six levels), strength_for()

namespace vault::core {

// How strong a password someone typed really is (M10). The generator knows exactly how random its
// own passwords are; a typed one may look long but follow a pattern an attacker tries first
// ("Password123!"). The scorer looks for such patterns and counts how many guesses each one is
// worth, the idea of the well-known "zxcvbn" estimator, written simply:
//   1. find every pattern in the password (common password, dictionary word, keyboard run, ...);
//   2. each costs only as many guesses as it's worth ("password" is guess number 1, not 26^8);
//   3. the score is the cheapest way to build the whole password from patterns and plain
//      characters (a shortest path over its positions).
// Nothing is stored or logged; temporary copies of the password are wiped.

// A kind of weakness found in a password (in order of seriousness, for ties).
enum class StrengthFinding {
    CommonPassword,  // on the list of most common passwords
    PersonalInfo,    // contains the credential's title, username or website name
    DictionaryWord,  // contains a common word
    KeyboardPattern, // keys next to each other (qwerty, asdf, 1qaz)
    Sequence,        // letters or digits in a row (abc, 9876)
    Repeat,          // the same character or chunk repeated (aaaa, abcabc)
    Date,            // a year or a date (1999, 12/05/98)
    TooShort,        // fewer than kRecommendedLength characters
};

inline constexpr std::size_t kRecommendedLength = 12;

struct StrengthReport {
    double guesses_log2 = 0;                // about 2^this many guesses to find it, i.e. "bits"
    Strength strength = Strength::Weak;     // strength_for(guesses_log2)
    std::vector<StrengthFinding> findings;  // each once, the one covering most of it first; empty if none
};

// One plain sentence for a finding. The sentences are fixed: they never contain any part of a password.
[[nodiscard]] std::string hint_for(StrengthFinding finding);
// The advice to show for a report: the hint for its most serious finding; for a weak or fair
// password with no finding, advice to make it longer; otherwise empty. A strong password only gets
// a hint if it contains the credential's own words.
[[nodiscard]] std::string strength_hint(const StrengthReport& report);

// The lines of a ranked list (most common first), lower case, without spaces at the ends; empty
// lines are skipped.
[[nodiscard]] std::vector<std::string> parse_ranked_list(std::string_view text);

class PasswordScorer {
public:
    // `common_passwords`: most common first (its rank is its guess count); `dictionary_words`:
    // e.g. the EFF word list. Both may be empty (then only the other patterns are found).
    PasswordScorer(const std::vector<std::string>& common_passwords, const std::vector<std::string>& dictionary_words);

    // `personal_info`: words an attacker would try for this credential: its title, username,
    // website. They're split into words of 3 or more letters or digits.
    [[nodiscard]] StrengthReport score(std::string_view password,
                                       const std::vector<std::string>& personal_info = {}) const;

private:
    std::unordered_map<std::string, int> common_;  // password -> rank (1 = most common)
    std::unordered_set<std::string> words_;
    std::size_t longest_common_ = 0;
    std::size_t longest_word_ = 0;
};

}  // namespace vault::core
