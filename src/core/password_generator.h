#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// The password generator (M9): random passwords, PINs and word passphrases, plus the numbers the
// Generator page shows about them (strength in bits, estimated crack time). Randomness comes only
// from libsodium (randombytes_uniform); call vault::core::initialize() first.
namespace vault::core {

inline constexpr int kMinPasswordLength = 8;
inline constexpr int kMaxPasswordLength = 64;
inline constexpr int kMinPinLength = 4;
inline constexpr int kMaxPinLength = 12;
inline constexpr int kMinWords = 3;
inline constexpr int kMaxWords = 10;
inline constexpr int kMaxMinimum = 10;      // "at least N of a kind" goes up to this
inline constexpr int kMaxPassphraseDigits = 4;
inline constexpr int kMaxPassphraseSymbols = 3;
inline constexpr int kMaxSeparatorLength = 5;
inline constexpr int kMaxPassphraseLength = 128;  // total-length limits and padding go up to this

// The symbols used when a website doesn't say which it allows.
inline constexpr std::string_view kDefaultSymbols = "!@#$%^&*()-_=+[]{};:,.?/~";

struct GeneratorOptions {
    int length = 20;
    bool uppercase = true;          // A-Z
    bool lowercase = true;          // a-z
    bool digits = true;             // 0-9
    bool symbols = true;            // !@#$%^&*()-_=+[]{};:,.?/~
    bool exclude_similar = false;   // leaves out i l I 1 o O 0 (easy to misread)
    bool avoid_ambiguous = false;   // leaves out ( ) [ ] { } / ; : , . ~ (some sites reject them)
    // Minimums: how many of a kind must appear (0..kMaxMinimum). They count only for a kind that is
    // switched on, and any kind that is on still appears at least once.
    int min_uppercase = 0;
    int min_lowercase = 0;
    int min_digits = 0;
    int min_symbols = 0;
    // The symbols a website allows, e.g. "!@#". Empty = kDefaultSymbols. Cleaned with clean_symbols().
    std::string custom_symbols;
    std::string exclude_chars;      // any characters never to use, e.g. "0O#"
    // Shape rules. Passwords that break one are thrown away and drawn again, so every password that
    // keeps the rules stays equally likely; the strength is then an estimate (`approximate`).
    bool start_with_letter = false;
    bool no_symbol_at_ends = false;       // the first and last characters aren't symbols
    bool no_repeated_characters = false;  // every character at most once
    bool no_identical_neighbours = false; // never the same character twice in a row ("aa")
    bool no_sequences = false;            // no runs of 3 like abc, cba, 123, 321, qwe, asd
};

enum class Capitalization {
    None,           // lunar-copper
    FirstLetter,    // Lunar-Copper
    AllCaps,        // LUNAR-COPPER
    Alternate,      // lunar-COPPER-garden
    OneWord,        // lunar-COPPER-garden (one random word)
    RandomLetters,  // luNaR-cOPpeR (each letter flips a coin)
};

// Where a passphrase's digits or symbols go.
enum class Placement {
    End,       // Lunar-Copper-42
    Start,     // 42-Lunar-Copper
    Between,   // Lunar-42-Copper (a random gap between two words)
    Attached,  // Lunar42-Copper (stuck to the end of a random word)
    Spread,    // Lunar4-Copper2 (one character after each of several random words)
};

struct PassphraseOptions {
    int words = 5;
    int min_word_length = 3;          // letters per word
    int max_word_length = 9;
    int min_total_length = 0;         // the whole passphrase; 0 = no limit
    int max_total_length = 0;
    bool no_repeated_words = false;
    bool unique_first_letters = false;  // every word starts with a different letter
    Capitalization capitalization = Capitalization::FirstLetter;
    std::string separator = "-";      // any text up to kMaxSeparatorLength; may be empty
    bool random_separator = false;    // a random digit or symbol between each pair of words instead
    int digits = 2;                   // 0..kMaxPassphraseDigits
    Placement digit_placement = Placement::End;
    int symbols = 0;                  // 0..kMaxPassphraseSymbols
    Placement symbol_placement = Placement::End;
    std::string symbol_set;           // allowed symbols; empty = kDefaultSymbols (cleaned)
    int pad_to_length = 0;            // repeat one random symbol at the end up to this length; 0 = off
};

struct PinOptions {
    int digits = 6;
    bool no_repeats_in_a_row = false;  // never the same digit twice in a row (1123)
    bool no_patterns = false;          // no runs like 123 / 321, no 1111, no repeated blocks (1212, 123123)
};

// A saved generator preset ("Save Rules" on the Generator page): the rules only, never a password.
// The plain-C++ twin of the UI's SavedRules (src/ui/generator_support.h), so storage (M14) can
// save it; it keeps all three option sets, like SavedRules, and `kind` says which one is used.
struct GeneratorPreset {
    enum class Kind { Characters, Words, Pin };
    std::string name;                 // UTF-8, at most kMaxPresetNameLength bytes (settings.h)
    Kind kind = Kind::Characters;
    GeneratorOptions options;         // Characters
    PassphraseOptions passphrase;     // Words
    PinOptions pin;                   // Pin
    int word_list = 0;                // 0: EFF Large, 1: EFF Short
};

enum class GeneratorError {
    None,
    LengthOutOfRange,
    NoCharacterSet,
    WordCountOutOfRange,
    NoWords,              // the word list (after the word-length range) has fewer than 2 words
    RequirementsTooLong,  // the minimums (plus one of each other kind) don't fit in the length
    RulesTooStrict,       // nothing that keeps every rule turned up (e.g. too few characters to never repeat)
};

struct GeneratedPassword {
    std::string password;   // empty when error != None
    GeneratorError error = GeneratorError::None;
    double entropy_bits = 0;  // how strong it is: log2 of how many equally likely results there were
    bool approximate = false; // shape rules or length limits were used: entropy_bits is an estimate
};

[[nodiscard]] GeneratedPassword generate_password(const GeneratorOptions& options);
[[nodiscard]] GeneratedPassword generate_pin(const PinOptions& options);
[[nodiscard]] GeneratedPassword generate_pin(int digits);
[[nodiscard]] GeneratedPassword generate_passphrase(const PassphraseOptions& options,
                                                    const std::vector<std::string>& word_list);

// The characters the options choose from, in a fixed order.
[[nodiscard]] std::string alphabet(const GeneratorOptions& options);

// Keeps only printable keyboard symbols (no letters, digits, spaces or non-ASCII), each once, in
// the order typed: "a!! @#" -> "!@#".
[[nodiscard]] std::string clean_symbols(std::string_view text);

// How many characters the options must place before filling the rest (one of each kind, or its
// minimum). More than options.length -> RequirementsTooLong.
[[nodiscard]] int required_characters(const GeneratorOptions& options);

// True if `text` holds a run of 3 like abc, cba, 123, 321 or 3 neighbouring keyboard keys (qwe, ewq).
[[nodiscard]] bool has_sequence(std::string_view text);

// The words of a dice word list ("11111<tab>abacus" per line); other lines, and words that aren't
// plain lowercase letters (e.g. "yo-yo"), are skipped.
[[nodiscard]] std::vector<std::string> parse_word_list(std::string_view text);

enum class Strength { Weak, Fair, Good, Strong, VeryStrong, Excellent };  // the six bar segments

struct PasswordAnalysis {
    int length = 0;               // characters (the text is ASCII)
    bool has_lowercase = false;
    bool has_uppercase = false;
    bool has_digit = false;
    bool has_symbol = false;
    int character_types = 0;      // how many of the four kinds it has
    double entropy_bits = 0;
    double crack_seconds = 0;     // on average, at kGuessesPerSecond
    Strength strength = Strength::Weak;
};

// A fast offline attacker: 10 billion guesses a second.
inline constexpr double kGuessesPerSecond = 1e10;

[[nodiscard]] Strength strength_for(double entropy_bits);
[[nodiscard]] PasswordAnalysis analyze(std::string_view password, double entropy_bits);

// Overwrites a secret's characters with zeros (sodium_memzero), then empties it.
void wipe_secret(std::string& text);

// "instantly", "3 hours", "12 years", "3.4 billion years", ...
[[nodiscard]] std::string describe_duration(double seconds);

// Recent Generations: the last few generated passwords, in memory only. Each one is wiped
// (sodium_memzero) when it is pushed out, expires, or the history is cleared.
class GenerationHistory {
public:
    static constexpr std::size_t kCapacity = 3;
    static constexpr std::int64_t kLifetimeSeconds = 5 * 60;

    // A password and what tells it apart from the others, none of which is secret.
    struct Item {
        std::string password;
        std::int64_t created_at = 0;  // seconds since 1970: the latest copy or save (it expires from there)
        std::uint64_t id = 0;         // stays the same while the item lives, so its description can change
        std::string action;           // what was done with it: "Copied", "Saved to “Netflix”"
        std::string shape;            // e.g. "20 characters · Strong", "5 words · My bank"
        Strength strength = Strength::Weak;
    };

    GenerationHistory() = default;
    GenerationHistory(const GenerationHistory&) = delete;             // no stray copies of secrets
    GenerationHistory& operator=(const GenerationHistory&) = delete;
    ~GenerationHistory();

    // Newest first. The same password again moves to the top with the new action, shape and time
    // (keeping its id), instead of appearing twice. Returns the item's id.
    std::uint64_t add(const std::string& password, std::int64_t now, std::string action = {}, std::string shape = {},
                      Strength strength = Strength::Weak);
    bool set_action(std::uint64_t id, std::string action);  // false if it is gone (expired or cleared)
    void expire(std::int64_t now);                            // drops those older than lifetime()
    void clear();
    // How long each item is kept (Settings: 1, 5 or 15 minutes); at least 1 second.
    void set_lifetime(std::int64_t seconds) { lifetime_ = seconds < 1 ? 1 : seconds; }
    [[nodiscard]] std::int64_t lifetime() const { return lifetime_; }
    [[nodiscard]] const std::vector<Item>& items() const { return items_; }

private:
    std::vector<Item> items_;
    std::uint64_t next_id_ = 1;
    std::int64_t lifetime_ = kLifetimeSeconds;
};

}  // namespace vault::core
