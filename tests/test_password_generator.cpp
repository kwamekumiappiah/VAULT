// Tests for the password generator. They check properties (length, which characters, spread),
// never print a generated password, and use synthetic word lists only.
#include <cctype>
#include <cmath>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "check.h"
#include "core/init.h"
#include "core/password_generator.h"

using vault::core::GenerationHistory;
using vault::core::GeneratorError;
using vault::core::GeneratorOptions;
using vault::core::PassphraseOptions;
using vault::core::Strength;

namespace {

bool only_from(const std::string& text, const std::string& allowed) {
    return text.find_first_not_of(allowed) == std::string::npos;
}

int count_digits(const std::string& text) {
    int n = 0;
    for (char c : text) {
        n += c >= '0' && c <= '9' ? 1 : 0;
    }
    return n;
}

bool near(double a, double b) {
    return std::fabs(a - b) < 0.01;
}

}  // namespace

int main() {
    CHECK(vault::core::initialize());
    const std::string upper = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    const std::string lower = "abcdefghijklmnopqrstuvwxyz";
    const std::string digits = "0123456789";
    const std::string symbols = "!@#$%^&*()-_=+[]{};:,.?/~";

    // --- Lengths and errors ---
    for (int length : {8, 20, 64}) {
        GeneratorOptions options;
        options.length = length;
        const auto result = vault::core::generate_password(options);
        CHECK(result.error == GeneratorError::None);
        CHECK(result.password.size() == static_cast<std::size_t>(length));
    }
    for (int length : {7, 65, 0, -3}) {
        GeneratorOptions options;
        options.length = length;
        const auto result = vault::core::generate_password(options);
        CHECK(result.error == GeneratorError::LengthOutOfRange);
        CHECK(result.password.empty());
    }
    {
        GeneratorOptions none;
        none.uppercase = none.lowercase = none.digits = none.symbols = false;
        CHECK(vault::core::generate_password(none).error == GeneratorError::NoCharacterSet);
        CHECK(vault::core::generate_password(none).password.empty());
    }

    // --- Only the chosen kinds, and every chosen kind at least once ---
    {
        GeneratorOptions only_digits;
        only_digits.uppercase = only_digits.lowercase = only_digits.symbols = false;
        GeneratorOptions letters;
        letters.digits = letters.symbols = false;
        GeneratorOptions all;
        bool kinds_ok = true;
        bool each_kind = true;
        for (int i = 0; i < 1000; ++i) {
            kinds_ok = kinds_ok && only_from(vault::core::generate_password(only_digits).password, digits);
            kinds_ok = kinds_ok && only_from(vault::core::generate_password(letters).password, upper + lower);
            all.length = 8;  // short: the "one of each" rule matters most
            const std::string p = vault::core::generate_password(all).password;
            each_kind = each_kind && p.find_first_of(upper) != std::string::npos &&
                        p.find_first_of(lower) != std::string::npos && p.find_first_of(digits) != std::string::npos &&
                        p.find_first_of(symbols) != std::string::npos;
        }
        CHECK(kinds_ok);
        CHECK(each_kind);
    }

    // --- Exclusions ---
    {
        GeneratorOptions options;
        options.exclude_similar = true;
        options.avoid_ambiguous = true;
        bool clean = true;
        for (int i = 0; i < 1000; ++i) {
            clean = clean && vault::core::generate_password(options).password.find_first_of("ilI1oO0()[]{}/;:,.~") ==
                                 std::string::npos;
        }
        CHECK(clean);
        CHECK(vault::core::alphabet(options).size() == 87 - 7 - 12);
    }

    // --- No repeats ---
    {
        std::set<std::string> seen;
        for (int i = 0; i < 1000; ++i) {
            seen.insert(vault::core::generate_password(GeneratorOptions{}).password);
        }
        CHECK(seen.size() == 1000);
    }

    // --- Even spread: each lowercase letter about 1/26 of 200,000 characters ---
    {
        GeneratorOptions options;
        options.uppercase = options.digits = options.symbols = false;
        options.length = 40;
        std::vector<int> counts(26, 0);
        for (int i = 0; i < 5000; ++i) {
            for (char c : vault::core::generate_password(options).password) {
                ++counts[static_cast<std::size_t>(c - 'a')];
            }
        }
        // Expected 7,692 each; the standard deviation is about 87, so +-700 (8 deviations) never
        // fails by chance, but a clearly biased generator would.
        bool even = true;
        for (int count : counts) {
            even = even && std::abs(count - 200000 / 26) < 700;
        }
        CHECK(even);
    }

    // --- Entropy and the alphabet ---
    {
        GeneratorOptions all;
        CHECK(vault::core::alphabet(all).size() == 87);
        CHECK(near(vault::core::generate_password(all).entropy_bits, 20 * std::log2(87.0)));
        all.length = 16;
        CHECK(near(vault::core::generate_password(all).entropy_bits, 16 * std::log2(87.0)));  // about 103 bits
    }

    // --- PINs ---
    {
        CHECK(vault::core::generate_pin(4).password.size() == 4);
        CHECK(vault::core::generate_pin(12).password.size() == 12);
        CHECK(vault::core::generate_pin(3).error == GeneratorError::LengthOutOfRange);
        CHECK(vault::core::generate_pin(13).error == GeneratorError::LengthOutOfRange);
        bool digits_only = true;
        for (int i = 0; i < 500; ++i) {
            digits_only = digits_only && only_from(vault::core::generate_pin(6).password, digits);
        }
        CHECK(digits_only);
        CHECK(near(vault::core::generate_pin(6).entropy_bits, 6 * std::log2(10.0)));
    }

    // --- Passphrases (a synthetic word list) ---
    {
        const std::vector<std::string> words = {"apple", "brick", "cloud", "delta", "ember", "frost", "grove", "haven"};
        PassphraseOptions options;
        const auto phrase = vault::core::generate_passphrase(options, words);
        CHECK(phrase.error == GeneratorError::None);
        // 5 capitalised words and 2 digits, joined by "-": Word-Word-Word-Word-Word-42
        int separators = 0;
        for (char c : phrase.password) {
            separators += c == '-' ? 1 : 0;
        }
        CHECK(separators == 5);
        CHECK(phrase.password[0] >= 'A' && phrase.password[0] <= 'Z');
        CHECK(only_from(phrase.password.substr(phrase.password.size() - 2), digits));
        CHECK(near(phrase.entropy_bits, 5 * std::log2(8.0) + std::log2(100.0)));

        PassphraseOptions plain;
        plain.words = 3;
        plain.separator = " ";
        plain.capitalization = vault::core::Capitalization::None;
        plain.digits = 0;
        const auto simple = vault::core::generate_passphrase(plain, words);
        CHECK(only_from(simple.password, lower + " "));
        CHECK(near(simple.entropy_bits, 3 * std::log2(8.0)));

        PassphraseOptions few;
        few.words = 2;
        CHECK(vault::core::generate_passphrase(few, words).error == GeneratorError::WordCountOutOfRange);
        few.words = 11;
        CHECK(vault::core::generate_passphrase(few, words).error == GeneratorError::WordCountOutOfRange);
        CHECK(vault::core::generate_passphrase(options, {}).error == GeneratorError::NoWords);
    }

    // --- Website rules: minimums and allowed symbols ---
    {
        auto count_of = [](const std::string& text, const std::string& set) {
            int n = 0;
            for (char c : text) {
                n += set.find(c) != std::string::npos ? 1 : 0;
            }
            return n;
        };
        GeneratorOptions rules;
        rules.length = 12;
        rules.min_digits = 3;
        rules.min_symbols = 2;
        rules.custom_symbols = "!@";
        CHECK(vault::core::required_characters(rules) == 1 + 1 + 3 + 2);
        bool ok = true;
        for (int i = 0; i < 1000; ++i) {
            const auto made = vault::core::generate_password(rules);
            ok = ok && made.error == GeneratorError::None && made.password.size() == 12 &&
                 count_of(made.password, digits) >= 3 && count_of(made.password, "!@") >= 2 &&
                 only_from(made.password, upper + lower + digits + "!@");
        }
        CHECK(ok);
        CHECK(near(vault::core::generate_password(rules).entropy_bits, 12 * std::log2(26.0 + 26 + 10 + 2)));

        // Exactly fits vs. one too many: 8 characters = upper + lower + 3 digits + 3 symbols.
        GeneratorOptions tight;
        tight.length = 8;
        tight.min_digits = 3;
        tight.min_symbols = 3;
        CHECK(vault::core::generate_password(tight).error == GeneratorError::None);
        tight.min_symbols = 4;
        CHECK(vault::core::generate_password(tight).error == GeneratorError::RequirementsTooLong);
        tight.symbols = false;  // a minimum for a kind that is off doesn't count
        CHECK(vault::core::required_characters(tight) == 1 + 1 + 3);
        CHECK(vault::core::generate_password(tight).error == GeneratorError::None);

        // Minimums above kMaxMinimum are held to it.
        GeneratorOptions big;
        big.min_digits = 50;
        CHECK(vault::core::required_characters(big) == 1 + 1 + vault::core::kMaxMinimum + 1);

        // Cleaning what was typed.
        CHECK(vault::core::clean_symbols("a!! @#9\t~") == "!@#~");
        CHECK(vault::core::clean_symbols("\xC3\xA9$") == "$");
        CHECK(vault::core::clean_symbols("abc 123").empty());
        GeneratorOptions junk;
        junk.custom_symbols = "abc";  // nothing usable: back to the default symbols
        CHECK(vault::core::alphabet(junk) == vault::core::alphabet(GeneratorOptions{}));

        // Exclusions still apply to the allowed symbols.
        GeneratorOptions only_ambiguous;
        only_ambiguous.uppercase = only_ambiguous.lowercase = only_ambiguous.digits = false;
        only_ambiguous.custom_symbols = "()";
        only_ambiguous.avoid_ambiguous = true;
        CHECK(vault::core::generate_password(only_ambiguous).error == GeneratorError::NoCharacterSet);
    }

    // --- Passphrase with a symbol ---
    {
        const std::vector<std::string> words = {"apple", "brick", "cloud", "delta"};
        PassphraseOptions options;
        options.symbols = 1;  // at the end, as its own piece: Word-...-Word-42-!
        const std::string symbols(vault::core::kDefaultSymbols);
        bool ok = true;
        for (int i = 0; i < 200; ++i) {
            const auto phrase = vault::core::generate_passphrase(options, words);
            const std::string& text = phrase.password;
            ok = ok && symbols.find(text.back()) != std::string::npos && text[text.size() - 2] == '-' &&
                 only_from(text.substr(text.size() - 4, 2), digits);
        }
        CHECK(ok);
        CHECK(near(vault::core::generate_passphrase(options, words).entropy_bits,
                   5 * std::log2(4.0) + std::log2(100.0) + std::log2(25.0)));
    }

    // --- More password rules ---
    {
        auto count_of = [](const std::string& text, std::string_view set) {
            int n = 0;
            for (char c : text) {
                n += set.find(c) != std::string_view::npos ? 1 : 0;
            }
            return n;
        };
        auto all_keep = [](const GeneratorOptions& options, auto rule) {
            bool ok = true;
            for (int i = 0; i < 300; ++i) {
                const auto made = vault::core::generate_password(options);
                ok = ok && made.error == GeneratorError::None && rule(made.password);
            }
            return ok;
        };
        GeneratorOptions mins;
        mins.min_uppercase = 6;
        mins.min_lowercase = 6;
        CHECK(all_keep(mins, [&](const std::string& p) { return count_of(p, upper) >= 6 && count_of(p, lower) >= 6; }));

        GeneratorOptions letter;
        letter.start_with_letter = true;
        letter.no_symbol_at_ends = true;
        CHECK(all_keep(letter, [](const std::string& p) {
            return std::isalpha(static_cast<unsigned char>(p.front())) && std::isalnum(static_cast<unsigned char>(p.back()));
        }));
        GeneratorOptions no_letters;
        no_letters.uppercase = no_letters.lowercase = false;
        no_letters.start_with_letter = true;
        CHECK(vault::core::generate_password(no_letters).error == GeneratorError::RulesTooStrict);

        GeneratorOptions excluded;
        excluded.exclude_chars = "aeiouAEIOU#";
        CHECK(all_keep(excluded, [](const std::string& p) { return p.find_first_of("aeiouAEIOU#") == std::string::npos; }));
        CHECK(vault::core::alphabet(excluded).size() == 87 - 11);

        GeneratorOptions unique;
        unique.length = 64;
        unique.no_repeated_characters = true;
        CHECK(all_keep(unique, [](const std::string& p) { return std::set<char>(p.begin(), p.end()).size() == p.size(); }));
        const auto unique_made = vault::core::generate_password(unique);
        CHECK(unique_made.approximate);
        double expected = 0;
        for (int i = 0; i < 64; ++i) {
            expected += std::log2(87.0 - i);
        }
        CHECK(near(unique_made.entropy_bits, expected));
        GeneratorOptions too_few;  // 12 digits can't be all different
        too_few.uppercase = too_few.lowercase = too_few.symbols = false;
        too_few.length = 12;
        too_few.no_repeated_characters = true;
        CHECK(vault::core::generate_password(too_few).error == GeneratorError::RulesTooStrict);

        GeneratorOptions shape;
        shape.no_identical_neighbours = true;
        shape.no_sequences = true;
        CHECK(all_keep(shape, [](const std::string& p) {
            for (std::size_t i = 1; i < p.size(); ++i) {
                if (p[i] == p[i - 1]) {
                    return false;
                }
            }
            return !vault::core::has_sequence(p);
        }));
        CHECK(!vault::core::generate_password(GeneratorOptions{}).approximate);

        CHECK(vault::core::has_sequence("xxabcxx"));
        CHECK(vault::core::has_sequence("x321x"));
        CHECK(vault::core::has_sequence("aQWEb"));
        CHECK(vault::core::has_sequence("lkj"));
        CHECK(vault::core::has_sequence("890"));
        CHECK(!vault::core::has_sequence("acegik"));
        CHECK(!vault::core::has_sequence("a1b2c3"));
    }

    // --- PIN rules ---
    {
        vault::core::PinOptions pin;
        pin.digits = 6;
        pin.no_repeats_in_a_row = true;
        pin.no_patterns = true;
        bool ok = true;
        for (int i = 0; i < 500; ++i) {
            const auto made = vault::core::generate_pin(pin);
            const std::string& p = made.password;
            for (std::size_t k = 1; k < p.size(); ++k) {
                ok = ok && p[k] != p[k - 1];
            }
            ok = ok && made.error == GeneratorError::None && !vault::core::has_sequence(p) && made.approximate;
        }
        CHECK(ok);
        vault::core::PinOptions blocks;  // 4 digits with no patterns: never 1212, 1111, 1234
        blocks.digits = 4;
        blocks.no_patterns = true;
        bool no_blocks = true;
        for (int i = 0; i < 2000; ++i) {
            const std::string p = vault::core::generate_pin(blocks).password;
            no_blocks = no_blocks && !(p[0] == p[2] && p[1] == p[3]);
        }
        CHECK(no_blocks);
    }

    // --- Passphrase rules ---
    {
        using vault::core::Capitalization;
        using vault::core::Placement;
        const std::vector<std::string> words = {"ant", "bear", "cobra", "dingo", "eagle", "falcon", "gecko", "heron",
                                                "ibis", "jackal", "koala", "lemur"};
        auto word_lengths_ok = [](const std::string& phrase, char separator, std::size_t low, std::size_t high) {
            std::size_t start = 0;
            while (start <= phrase.size()) {
                std::size_t end = phrase.find(separator, start);
                if (end == std::string::npos) {
                    end = phrase.size();
                }
                const std::size_t n = end - start;
                if (n < low || n > high) {
                    return false;
                }
                start = end + 1;
            }
            return true;
        };
        PassphraseOptions sized;
        sized.min_word_length = 4;
        sized.max_word_length = 5;
        sized.digits = 0;
        bool ok = true;
        for (int i = 0; i < 300; ++i) {
            ok = ok && word_lengths_ok(vault::core::generate_passphrase(sized, words).password, '-', 4, 5);
        }
        CHECK(ok);
        CHECK(near(vault::core::generate_passphrase(sized, words).entropy_bits, 5 * std::log2(9.0)));  // 9 words have 4-5 letters
        sized.min_word_length = 8;
        CHECK(vault::core::generate_passphrase(sized, words).error == GeneratorError::NoWords);

        PassphraseOptions caps;
        caps.digits = 0;
        caps.capitalization = Capitalization::AllCaps;
        const std::string all_caps = vault::core::generate_passphrase(caps, words).password;
        CHECK(only_from(all_caps, upper + "-"));
        caps.capitalization = Capitalization::None;
        CHECK(only_from(vault::core::generate_passphrase(caps, words).password, lower + "-"));
        caps.capitalization = Capitalization::Alternate;
        caps.separator = " ";
        const std::string alternate = vault::core::generate_passphrase(caps, words).password;
        const std::size_t first_gap = alternate.find(' ');
        const std::size_t second_gap = alternate.find(' ', first_gap + 1);
        CHECK(only_from(alternate.substr(0, first_gap), lower));
        CHECK(only_from(alternate.substr(first_gap + 1, second_gap - first_gap - 1), upper));
        caps.capitalization = Capitalization::OneWord;
        CHECK(near(vault::core::generate_passphrase(caps, words).entropy_bits, 5 * std::log2(12.0) + std::log2(5.0)));

        PassphraseOptions placed;
        placed.capitalization = Capitalization::None;
        placed.digits = 3;
        placed.digit_placement = Placement::Start;
        const std::string start = vault::core::generate_passphrase(placed, words).password;
        CHECK(only_from(start.substr(0, 3), digits) && start[3] == '-');
        placed.digit_placement = Placement::Between;
        bool between_ok = true;
        for (int i = 0; i < 200; ++i) {
            const std::string p = vault::core::generate_passphrase(placed, words).password;
            between_ok = between_ok && !std::isdigit(static_cast<unsigned char>(p.front())) &&
                         !std::isdigit(static_cast<unsigned char>(p.back())) && p.find("-") != std::string::npos;
        }
        CHECK(between_ok);
        placed.digit_placement = Placement::Attached;
        placed.separator = "";
        placed.capitalization = Capitalization::FirstLetter;
        const auto attached = vault::core::generate_passphrase(placed, words);
        CHECK(near(attached.entropy_bits, 5 * std::log2(12.0) + 3 * std::log2(10.0) + std::log2(5.0)));
        placed.digits = 2;
        placed.digit_placement = Placement::Spread;
        placed.symbols = 2;
        placed.symbol_set = "!?";
        placed.symbol_placement = Placement::End;
        placed.separator = "-";
        const std::string spread = vault::core::generate_passphrase(placed, words).password;
        CHECK(count_digits(spread) == 2);
        CHECK(spread.substr(spread.size() - 3, 1) == "-" && only_from(spread.substr(spread.size() - 2), "!?"));

        PassphraseOptions joined;
        joined.random_separator = true;
        joined.digits = 0;
        joined.symbol_set = "#";
        const std::string random_sep = vault::core::generate_passphrase(joined, words).password;
        CHECK(only_from(random_sep, upper + lower + digits + "#"));

        PassphraseOptions unique_words;
        unique_words.words = 10;
        unique_words.no_repeated_words = true;
        unique_words.unique_first_letters = true;
        unique_words.digits = 0;
        bool firsts_ok = true;
        for (int i = 0; i < 100; ++i) {
            const auto made = vault::core::generate_passphrase(unique_words, words);
            std::set<char> firsts;
            std::size_t start_at = 0;
            const std::string& p = made.password;
            while (start_at < p.size()) {
                firsts.insert(static_cast<char>(std::tolower(static_cast<unsigned char>(p[start_at]))));
                const std::size_t dash = p.find('-', start_at);
                start_at = dash == std::string::npos ? p.size() : dash + 1;
            }
            firsts_ok = firsts_ok && firsts.size() == 10 && made.approximate;
        }
        CHECK(firsts_ok);
        unique_words.words = 10;
        const std::vector<std::string> same_letter = {"ant", "apple", "axe", "arm", "ash"};
        CHECK(vault::core::generate_passphrase(unique_words, same_letter).error == GeneratorError::RulesTooStrict);

        PassphraseOptions padded;
        padded.words = 3;
        padded.digits = 0;
        padded.pad_to_length = 40;
        padded.symbol_set = "*";
        const std::string pad = vault::core::generate_passphrase(padded, words).password;
        CHECK(pad.size() == 40 && pad.back() == '*');

        PassphraseOptions limits;
        limits.words = 3;
        limits.digits = 0;
        limits.max_total_length = 14;
        bool short_ok = true;
        for (int i = 0; i < 100; ++i) {
            const auto made = vault::core::generate_passphrase(limits, words);
            short_ok = short_ok && made.error == GeneratorError::None && made.password.size() <= 14;
        }
        CHECK(short_ok);
        limits.max_total_length = 5;  // 3 words can't fit in 5 characters
        CHECK(vault::core::generate_passphrase(limits, words).error == GeneratorError::RulesTooStrict);
        limits.max_total_length = 0;
        limits.min_total_length = 20;
        CHECK(vault::core::generate_passphrase(limits, words).password.size() >= 20);
    }

    // --- Recent Generations: descriptions, one entry per password, renaming ---
    {
        vault::core::GenerationHistory history;
        const auto a = history.add("Synthetic-One-1", 100, "Copied", "15 characters · Custom", vault::core::Strength::Good);
        const auto b = history.add("Synthetic-Two-2", 110, "Copied", "15 characters · Custom");
        CHECK(a != b);
        CHECK(history.items().size() == 2 && history.items()[0].id == b);
        const auto again = history.add("Synthetic-One-1", 120, "Saved as a new credential", "15 characters · Custom");
        CHECK(again == a);                          // the same password keeps its id...
        CHECK(history.items().size() == 2);         // ...and isn't listed twice
        CHECK(history.items()[0].id == a);          // it moved to the top
        CHECK(history.items()[0].action == "Saved as a new credential");
        CHECK(history.items()[0].created_at == 120);  // and its 5 minutes start again
        CHECK(history.set_action(a, "Saved to \"Demo Bank\""));
        CHECK(history.items()[0].action == "Saved to \"Demo Bank\"");
        history.add("Synthetic-Three-3", 130);
        history.add("Synthetic-Four-4", 140);      // pushes out the oldest (b)
        CHECK(history.items().size() == vault::core::GenerationHistory::kCapacity);
        CHECK(!history.set_action(b, "gone"));
        history.expire(120 + vault::core::GenerationHistory::kLifetimeSeconds);
        CHECK(history.items().size() == 2);         // a expired; the two newest remain
    }

    // --- Reading a dice word list ---
    {
        const auto words =
            vault::core::parse_word_list("11111\tabacus\r\n11112\tabdomen\n\nnot a word line\n11113\tzoom\n11114\tyo-yo");
        CHECK(words.size() == 3);  // "yo-yo" isn't plain letters: skipped
        CHECK(words[0] == "abacus");
        CHECK(words[1] == "abdomen");  // the Windows line ending is dropped
        CHECK(words[2] == "zoom");
    }

    // --- Analysis ---
    {
        const auto a = vault::core::analyze("Ab3$efgh", 52.0);
        CHECK(a.length == 8);
        CHECK(a.has_lowercase && a.has_uppercase && a.has_digit && a.has_symbol);
        CHECK(a.character_types == 4);
        CHECK(a.strength == Strength::Good);
        CHECK(near(a.crack_seconds, std::pow(2.0, 51) / 1e10));
        const auto pin = vault::core::analyze("123456", 6 * std::log2(10.0));
        CHECK(pin.character_types == 1);
        CHECK(pin.strength == Strength::Weak);
        CHECK(vault::core::strength_for(27.9) == Strength::Weak);
        CHECK(vault::core::strength_for(28) == Strength::Fair);
        CHECK(vault::core::strength_for(36) == Strength::Good);
        CHECK(vault::core::strength_for(60) == Strength::Strong);
        CHECK(vault::core::strength_for(80) == Strength::VeryStrong);
        CHECK(vault::core::strength_for(99.9) == Strength::VeryStrong);
        CHECK(vault::core::strength_for(100) == Strength::Excellent);
    }

    // --- Describing crack times ---
    {
        CHECK(vault::core::describe_duration(0.2) == "instantly");
        CHECK(vault::core::describe_duration(1) == "1 second");
        CHECK(vault::core::describe_duration(45) == "45 seconds");
        CHECK(vault::core::describe_duration(3 * 3600 + 5) == "3 hours");
        CHECK(vault::core::describe_duration(2 * 86400) == "2 days");
        const double year = 365.25 * 86400;
        CHECK(vault::core::describe_duration(12 * year) == "12 years");
        CHECK(vault::core::describe_duration(3.4e9 * year) == "3.4 billion years");
        CHECK(vault::core::describe_duration(3e12 * year) == "3 trillion years");
        CHECK(vault::core::describe_duration(250e3 * year) == "250 thousand years");
        CHECK(vault::core::describe_duration(5e22 * year) == "more than a sextillion years");
    }

    // --- Recent Generations ---
    {
        GenerationHistory history;
        history.add("synthetic-one", 1000);
        history.add("synthetic-two", 1100);
        history.add("synthetic-three", 1200);
        history.add("synthetic-four", 1300);  // pushes out the oldest
        CHECK(history.items().size() == 3);
        CHECK(history.items()[0].password == "synthetic-four");  // newest first
        CHECK(history.items()[2].password == "synthetic-two");
        history.expire(1100 + GenerationHistory::kLifetimeSeconds);  // "two" is 5 minutes old
        CHECK(history.items().size() == 2);
        CHECK(history.items().back().password == "synthetic-three");
        history.clear();
        CHECK(history.items().empty());
    }
    {
        std::string secret = "synthetic-secret";
        vault::core::wipe_secret(secret);
        CHECK(secret.empty());
    }

    // Recent Generations: a shorter or longer lifetime from Settings.
    {
        GenerationHistory history;
        CHECK(history.lifetime() == GenerationHistory::kLifetimeSeconds);
        history.set_lifetime(60);
        history.add("synthetic-one", 1000);
        history.expire(1059);
        CHECK(history.items().size() == 1);
        history.expire(1060);
        CHECK(history.items().empty());
        history.set_lifetime(0);  // never below 1 second
        CHECK(history.lifetime() == 1);
    }

    return vault::test::result();
}
