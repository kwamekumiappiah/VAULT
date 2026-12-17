#include "core/password_generator.h"

#include <sodium.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace vault::core {

namespace {

constexpr std::string_view kUpper = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";
constexpr std::string_view kLower = "abcdefghijklmnopqrstuvwxyz";
constexpr std::string_view kDigits = "0123456789";
constexpr std::string_view kSymbols = kDefaultSymbols;
constexpr std::string_view kSimilar = "ilI1oO0";
constexpr std::string_view kAmbiguous = "()[]{}/;:,.~";
// Candidates that break a shape rule are drawn again, this many times at most before giving up.
constexpr int kMaxAttempts = 20000;

// A random number from 0 to n - 1, every value equally likely. libsodium avoids "modulo bias":
// it throws away the few random values that would make some results more likely than others.
std::uint32_t uniform(std::size_t n) {
    return randombytes_uniform(static_cast<std::uint32_t>(n));
}

// Overwrites a string's characters with zeros (a copy of a secret we are done with).
void wipe(std::string& text) {
    if (!text.empty()) {
        sodium_memzero(text.data(), text.size());
    }
    text.clear();
}

void wipe(std::vector<std::string>& texts) {
    for (std::string& text : texts) {
        wipe(text);
    }
    texts.clear();
}

bool is_letter(char c) {
    return std::isalpha(static_cast<unsigned char>(c)) != 0;
}

bool is_symbol(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) == 0;
}

// One kind of character, with the options' exclusions taken out.
std::string filtered(std::string_view set, const GeneratorOptions& options) {
    std::string result;
    for (char c : set) {
        const bool similar = options.exclude_similar && kSimilar.find(c) != std::string_view::npos;
        const bool ambiguous = options.avoid_ambiguous && kAmbiguous.find(c) != std::string_view::npos;
        const bool excluded = options.exclude_chars.find(c) != std::string::npos;
        if (!similar && !ambiguous && !excluded) {
            result += c;
        }
    }
    return result;
}

// One chosen kind: its characters and how many of them must appear.
struct CharacterSet {
    std::string chars;
    int required = 1;
};

std::vector<CharacterSet> chosen_sets(const GeneratorOptions& options) {
    const std::string custom = clean_symbols(options.custom_symbols);
    const std::string_view symbols = custom.empty() ? kSymbols : std::string_view(custom);
    struct Kind {
        bool on;
        std::string_view set;
        int minimum;
    };
    const Kind kinds[] = {{options.uppercase, kUpper, std::clamp(options.min_uppercase, 1, kMaxMinimum)},
                          {options.lowercase, kLower, std::clamp(options.min_lowercase, 1, kMaxMinimum)},
                          {options.digits, kDigits, std::clamp(options.min_digits, 1, kMaxMinimum)},
                          {options.symbols, symbols, std::clamp(options.min_symbols, 1, kMaxMinimum)}};
    std::vector<CharacterSet> sets;
    for (const Kind& kind : kinds) {
        if (kind.on) {
            std::string chars = filtered(kind.set, options);
            if (!chars.empty()) {
                sets.push_back({std::move(chars), kind.minimum});
            }
        }
    }
    return sets;
}

// Fisher-Yates: from the last position to the first, swap each with a random position at or
// before it. Every order is equally likely.
void shuffle(std::string& text) {
    for (std::size_t i = text.size(); i > 1; --i) {
        std::swap(text[i - 1], text[uniform(i)]);
    }
}

bool keeps_shape_rules(const std::string& password, const GeneratorOptions& options) {
    if (password.empty()) {
        return false;
    }
    if (options.start_with_letter && !is_letter(password.front())) {
        return false;
    }
    if (options.no_symbol_at_ends && (is_symbol(password.front()) || is_symbol(password.back()))) {
        return false;
    }
    if (options.no_identical_neighbours) {
        for (std::size_t i = 1; i < password.size(); ++i) {
            if (password[i] == password[i - 1]) {
                return false;
            }
        }
    }
    return !(options.no_sequences && has_sequence(password));
}

// One random password from the sets (before the shape rules are checked).
std::string draw_password(const GeneratorOptions& options, const std::vector<CharacterSet>& sets, const std::string& all) {
    const auto length = static_cast<std::size_t>(options.length);
    std::string password;
    password.reserve(length);
    if (options.no_repeated_characters) {
        // Without putting back: each character drawn leaves the pool.
        std::string pool = all;
        for (const CharacterSet& set : sets) {
            std::string chars = set.chars;
            for (int i = 0; i < set.required; ++i) {
                const std::size_t k = static_cast<std::size_t>(i);
                std::swap(chars[k], chars[k + uniform(chars.size() - k)]);
                password += chars[k];
                pool.erase(pool.find(chars[k]), 1);
            }
            wipe(chars);
        }
        while (password.size() < length) {
            const std::size_t index = uniform(pool.size());
            password += pool[index];
            pool.erase(index, 1);
        }
        wipe(pool);
    } else {
        for (const CharacterSet& set : sets) {
            for (int i = 0; i < set.required; ++i) {  // one of every chosen kind, or its minimum
                password += set.chars[uniform(set.chars.size())];
            }
        }
        while (password.size() < length) {
            password += all[uniform(all.size())];
        }
    }
    shuffle(password);  // so the guaranteed ones aren't always at the start
    return password;
}

bool repeats_a_block(std::string_view text) {
    for (std::size_t block = 1; block <= text.size() / 2; ++block) {
        if (text.size() % block != 0) {
            continue;
        }
        bool repeated = true;
        for (std::size_t i = block; i < text.size() && repeated; ++i) {
            repeated = text[i] == text[i - block];
        }
        if (repeated) {
            return true;
        }
    }
    return false;
}

std::string capitalized(std::string word, Capitalization style, bool upper) {
    for (std::size_t i = 0; i < word.size(); ++i) {
        const auto c = static_cast<unsigned char>(word[i]);
        bool make_upper = false;
        switch (style) {
        case Capitalization::None: break;
        case Capitalization::FirstLetter: make_upper = i == 0; break;
        case Capitalization::AllCaps: make_upper = true; break;
        case Capitalization::Alternate:
        case Capitalization::OneWord: make_upper = upper; break;
        case Capitalization::RandomLetters: make_upper = uniform(2) == 1; break;
        }
        word[i] = static_cast<char>(make_upper ? std::toupper(c) : std::tolower(c));
    }
    return word;
}

// A passphrase piece: a word, or a chunk of digits or symbols standing on its own.
struct Piece {
    std::string text;
    bool word = false;
};

// Puts `chunk` where `placement` says. Returns log2 of how many places it could have gone.
double place(std::vector<Piece>& pieces, std::string& chunk, Placement placement) {
    if (chunk.empty()) {
        return 0;
    }
    std::vector<std::size_t> words;
    for (std::size_t i = 0; i < pieces.size(); ++i) {
        if (pieces[i].word) {
            words.push_back(i);
        }
    }
    double bits = 0;
    switch (placement) {
    case Placement::End:
        pieces.push_back({chunk, false});
        break;
    case Placement::Start:
        pieces.insert(pieces.begin(), Piece{chunk, false});
        break;
    case Placement::Between: {
        const std::size_t gaps = pieces.size() - 1;  // between two pieces, never at an end
        pieces.insert(pieces.begin() + static_cast<std::ptrdiff_t>(1 + uniform(gaps)), Piece{chunk, false});
        bits = std::log2(static_cast<double>(gaps));
        break;
    }
    case Placement::Attached:
        pieces[words[uniform(words.size())]].text += chunk;
        bits = std::log2(static_cast<double>(words.size()));
        break;
    case Placement::Spread:
        for (char c : chunk) {
            pieces[words[uniform(words.size())]].text += c;
        }
        bits = static_cast<double>(chunk.size()) * std::log2(static_cast<double>(words.size()));
        break;
    }
    wipe(chunk);
    return bits;
}

}  // namespace

std::string alphabet(const GeneratorOptions& options) {
    std::string all;
    for (const CharacterSet& set : chosen_sets(options)) {
        all += set.chars;
    }
    return all;
}

std::string clean_symbols(std::string_view text) {
    std::string result;
    for (char c : text) {
        const auto u = static_cast<unsigned char>(c);
        const bool symbol = u > 0x20 && u < 0x7F && !std::isalnum(u);
        if (symbol && result.find(c) == std::string::npos) {
            result += c;
        }
    }
    return result;
}

int required_characters(const GeneratorOptions& options) {
    int total = 0;
    for (const CharacterSet& set : chosen_sets(options)) {
        total += set.required;
    }
    return total;
}

bool has_sequence(std::string_view text) {
    static constexpr std::string_view kRows[] = {"qwertyuiop", "asdfghjkl", "zxcvbnm", "1234567890"};
    for (std::size_t i = 0; i + 2 < text.size(); ++i) {
        const char a = static_cast<char>(std::tolower(static_cast<unsigned char>(text[i])));
        const char b = static_cast<char>(std::tolower(static_cast<unsigned char>(text[i + 1])));
        const char c = static_cast<char>(std::tolower(static_cast<unsigned char>(text[i + 2])));
        const bool letters = is_letter(a) && is_letter(b) && is_letter(c);
        const bool digits = std::isdigit(static_cast<unsigned char>(a)) && std::isdigit(static_cast<unsigned char>(b)) &&
                            std::isdigit(static_cast<unsigned char>(c));
        if ((letters || digits) && ((b == a + 1 && c == b + 1) || (b == a - 1 && c == b - 1))) {
            return true;
        }
        const char run[] = {a, b, c, '\0'};
        const char back[] = {c, b, a, '\0'};
        for (std::string_view row : kRows) {
            if (row.find(run) != std::string_view::npos || row.find(back) != std::string_view::npos) {
                return true;
            }
        }
    }
    return false;
}

GeneratedPassword generate_password(const GeneratorOptions& options) {
    GeneratedPassword result;
    if (options.length < kMinPasswordLength || options.length > kMaxPasswordLength) {
        result.error = GeneratorError::LengthOutOfRange;
        return result;
    }
    const std::vector<CharacterSet> sets = chosen_sets(options);
    if (sets.empty()) {
        result.error = GeneratorError::NoCharacterSet;
        return result;
    }
    if (required_characters(options) > options.length) {
        result.error = GeneratorError::RequirementsTooLong;
        return result;
    }
    const std::string all = alphabet(options);
    const auto n = static_cast<double>(all.size());
    if (options.no_repeated_characters) {
        bool fits = all.size() >= static_cast<std::size_t>(options.length);
        for (const CharacterSet& set : sets) {
            fits = fits && set.chars.size() >= static_cast<std::size_t>(set.required);
        }
        if (!fits) {
            result.error = GeneratorError::RulesTooStrict;
            return result;
        }
    }
    const bool hasLetters = all.find_first_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz") != std::string::npos;
    if (options.start_with_letter && !hasLetters) {
        result.error = GeneratorError::RulesTooStrict;
        return result;
    }
    const bool shaped = options.start_with_letter || options.no_symbol_at_ends || options.no_identical_neighbours ||
                        options.no_sequences;
    for (int attempt = 0; attempt < kMaxAttempts; ++attempt) {
        std::string password = draw_password(options, sets, all);
        if (!shaped || keeps_shape_rules(password, options)) {
            result.password = password;
            wipe(password);
            break;
        }
        wipe(password);
    }
    if (result.password.empty()) {
        result.error = GeneratorError::RulesTooStrict;
        return result;
    }
    if (options.no_repeated_characters) {
        for (int i = 0; i < options.length; ++i) {
            result.entropy_bits += std::log2(n - i);  // n * (n-1) * ... choices
        }
    } else {
        result.entropy_bits = options.length * std::log2(n);
    }
    result.approximate = shaped || options.no_repeated_characters;
    return result;
}

GeneratedPassword generate_pin(const PinOptions& options) {
    GeneratedPassword result;
    if (options.digits < kMinPinLength || options.digits > kMaxPinLength) {
        result.error = GeneratorError::LengthOutOfRange;
        return result;
    }
    for (int attempt = 0; attempt < kMaxAttempts; ++attempt) {
        std::string pin;
        for (int i = 0; i < options.digits; ++i) {
            pin += kDigits[uniform(kDigits.size())];
        }
        bool ok = true;
        if (options.no_repeats_in_a_row) {
            for (std::size_t i = 1; i < pin.size() && ok; ++i) {
                ok = pin[i] != pin[i - 1];
            }
        }
        if (ok && options.no_patterns) {
            ok = !has_sequence(pin) && !repeats_a_block(pin);
        }
        if (ok) {
            result.password = pin;
            wipe(pin);
            break;
        }
        wipe(pin);
    }
    if (result.password.empty()) {
        result.error = GeneratorError::RulesTooStrict;
        return result;
    }
    result.entropy_bits = options.digits * std::log2(10.0);
    result.approximate = options.no_repeats_in_a_row || options.no_patterns;
    return result;
}

GeneratedPassword generate_pin(int digits) {
    PinOptions options;
    options.digits = digits;
    return generate_pin(options);
}

GeneratedPassword generate_passphrase(const PassphraseOptions& options, const std::vector<std::string>& word_list) {
    GeneratedPassword result;
    if (options.words < kMinWords || options.words > kMaxWords) {
        result.error = GeneratorError::WordCountOutOfRange;
        return result;
    }
    std::vector<const std::string*> pool;  // the words within the length range
    for (const std::string& word : word_list) {
        const int letters = static_cast<int>(word.size());
        if (!word.empty() && letters >= options.min_word_length && letters <= options.max_word_length) {
            pool.push_back(&word);
        }
    }
    if (pool.size() < 2) {
        result.error = GeneratorError::NoWords;
        return result;
    }
    const auto words = static_cast<std::size_t>(options.words);
    std::string firsts;
    for (const std::string* word : pool) {
        if (firsts.find(word->front()) == std::string::npos) {
            firsts += word->front();
        }
    }
    if ((options.no_repeated_words && pool.size() < words) || (options.unique_first_letters && firsts.size() < words)) {
        result.error = GeneratorError::RulesTooStrict;
        return result;
    }
    const std::string custom = clean_symbols(options.symbol_set);
    const std::string symbols = custom.empty() ? std::string(kSymbols) : custom;
    const int digit_count = std::clamp(options.digits, 0, kMaxPassphraseDigits);
    const int symbol_count = std::clamp(options.symbols, 0, kMaxPassphraseSymbols);
    std::string separator = options.separator.substr(0, kMaxSeparatorLength);
    const std::string between = std::string(kDigits) + symbols;  // for the random separator

    double bits = 0;
    bool done = false;
    for (int attempt = 0; attempt < kMaxAttempts && !done; ++attempt) {
        bits = 0;
        // The words
        std::vector<std::string> chosen;
        const std::size_t one_upper = uniform(words);  // the OneWord style's word
        for (std::size_t i = 0; i < words; ++i) {
            std::size_t pick = 0;
            for (;;) {
                pick = uniform(pool.size());
                const std::string& word = *pool[pick];
                bool clash = false;
                for (const std::string& taken : chosen) {
                    const bool same = taken.size() == word.size() &&
                                      std::equal(taken.begin(), taken.end(), word.begin(), [](char x, char y) {
                                          return std::tolower(static_cast<unsigned char>(x)) == y;
                                      });
                    clash = clash || (options.no_repeated_words && same) ||
                            (options.unique_first_letters &&
                             std::tolower(static_cast<unsigned char>(taken.front())) == word.front());
                }
                if (!clash) {
                    break;
                }
            }
            const bool upper = options.capitalization == Capitalization::Alternate ? i % 2 == 1 : i == one_upper;
            chosen.push_back(capitalized(*pool[pick], options.capitalization, upper));
            bits += std::log2(static_cast<double>(pool.size()));
        }
        if (options.capitalization == Capitalization::OneWord) {
            bits += std::log2(static_cast<double>(words));
        }
        if (options.capitalization == Capitalization::RandomLetters) {
            for (const std::string& word : chosen) {
                bits += static_cast<double>(word.size());  // one coin per letter
            }
        }
        std::vector<Piece> pieces;
        for (std::string& word : chosen) {
            pieces.push_back({word, true});
        }
        wipe(chosen);

        // The digits, then the symbols
        std::string chunk;
        for (int i = 0; i < digit_count; ++i) {
            chunk += kDigits[uniform(kDigits.size())];
        }
        bits += digit_count * std::log2(10.0) + place(pieces, chunk, options.digit_placement);
        for (int i = 0; i < symbol_count; ++i) {
            chunk += symbols[uniform(symbols.size())];
        }
        bits += symbol_count * std::log2(static_cast<double>(symbols.size())) + place(pieces, chunk, options.symbol_placement);

        // Joined
        std::string phrase;
        for (std::size_t i = 0; i < pieces.size(); ++i) {
            if (i > 0) {
                if (options.random_separator) {
                    phrase += between[uniform(between.size())];
                    bits += std::log2(static_cast<double>(between.size()));
                } else {
                    phrase += separator;
                }
            }
            phrase += pieces[i].text;
            wipe(pieces[i].text);
        }
        const auto pad = static_cast<std::size_t>(std::clamp(options.pad_to_length, 0, kMaxPassphraseLength));
        if (pad > phrase.size()) {
            const char padding = symbols[uniform(symbols.size())];
            bits += std::log2(static_cast<double>(symbols.size()));
            phrase.append(pad - phrase.size(), padding);
        }
        const int length = static_cast<int>(phrase.size());
        const bool too_short = options.min_total_length > 0 && length < options.min_total_length;
        const bool too_long = options.max_total_length > 0 && length > options.max_total_length;
        if (!too_short && !too_long) {
            result.password = phrase;
            done = true;
        }
        wipe(phrase);
    }
    wipe(separator);
    if (!done) {
        result.error = GeneratorError::RulesTooStrict;
        return result;
    }
    result.entropy_bits = bits;
    result.approximate = options.no_repeated_words || options.unique_first_letters || options.min_total_length > 0 ||
                         options.max_total_length > 0 || options.capitalization == Capitalization::RandomLetters;
    return result;
}

std::vector<std::string> parse_word_list(std::string_view text) {
    std::vector<std::string> words;
    std::size_t start = 0;
    while (start < text.size()) {
        std::size_t end = text.find('\n', start);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        std::string_view line = text.substr(start, end - start);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        const std::size_t tab = line.find('\t');
        if (tab != std::string_view::npos && tab + 1 < line.size()) {
            const std::string_view word = line.substr(tab + 1);
            const bool letters = std::all_of(word.begin(), word.end(), [](char c) { return c >= 'a' && c <= 'z'; });
            if (letters) {
                words.emplace_back(word);
            }
        }
        start = end + 1;
    }
    return words;
}

Strength strength_for(double entropy_bits) {
    if (entropy_bits >= 100) {
        return Strength::Excellent;
    }
    if (entropy_bits >= 80) {
        return Strength::VeryStrong;
    }
    if (entropy_bits >= 60) {
        return Strength::Strong;
    }
    if (entropy_bits >= 36) {
        return Strength::Good;
    }
    if (entropy_bits >= 28) {
        return Strength::Fair;
    }
    return Strength::Weak;
}

PasswordAnalysis analyze(std::string_view password, double entropy_bits) {
    PasswordAnalysis result;
    result.length = static_cast<int>(password.size());
    for (char c : password) {
        if (c >= 'a' && c <= 'z') {
            result.has_lowercase = true;
        } else if (c >= 'A' && c <= 'Z') {
            result.has_uppercase = true;
        } else if (c >= '0' && c <= '9') {
            result.has_digit = true;
        } else {
            result.has_symbol = true;
        }
    }
    result.character_types = int{result.has_lowercase} + int{result.has_uppercase} + int{result.has_digit} +
                             int{result.has_symbol};
    result.entropy_bits = entropy_bits;
    // On average an attacker finds it halfway through all the possibilities.
    result.crack_seconds = std::pow(2.0, entropy_bits - 1) / kGuessesPerSecond;
    result.strength = strength_for(entropy_bits);
    return result;
}

std::string describe_duration(double seconds) {
    if (!(seconds >= 1)) {
        return "instantly";
    }
    const auto plural = [](double count, const char* unit) {
        const long long whole = static_cast<long long>(count);
        return std::to_string(whole) + " " + unit + (whole == 1 ? "" : "s");
    };
    constexpr double kMinute = 60, kHour = 3600, kDay = 86400, kYear = 365.25 * kDay;
    if (seconds < kMinute) {
        return plural(seconds, "second");
    }
    if (seconds < kHour) {
        return plural(seconds / kMinute, "minute");
    }
    if (seconds < kDay) {
        return plural(seconds / kHour, "hour");
    }
    if (seconds < kYear) {
        return plural(seconds / kDay, "day");
    }
    const double years = seconds / kYear;
    if (years < 1000) {
        return plural(years, "year");
    }
    const std::pair<double, const char*> scales[] = {
        {1e18, "quintillion"}, {1e15, "quadrillion"}, {1e12, "trillion"}, {1e9, "billion"}, {1e6, "million"}, {1e3, "thousand"}};
    if (years >= 1e21) {
        return "more than a sextillion years";
    }
    for (const auto& [size, name] : scales) {
        if (years >= size) {
            char number[16];
            const double value = years / size;
            std::snprintf(number, sizeof number, value < 10 ? "%.1f" : "%.0f", value);
            std::string text = number;
            if (text.size() > 2 && text.compare(text.size() - 2, 2, ".0") == 0) {
                text.resize(text.size() - 2);  // "3.0" -> "3"
            }
            return text + " " + name + " years";
        }
    }
    return plural(years, "year");
}

void wipe_secret(std::string& text) {
    wipe(text);
}

GenerationHistory::~GenerationHistory() {
    clear();
}

std::uint64_t GenerationHistory::add(const std::string& password, std::int64_t now, std::string action,
                                     std::string shape, Strength strength) {
    std::uint64_t id = 0;
    for (auto it = items_.begin(); it != items_.end(); ++it) {
        if (it->password.size() == password.size() &&
            sodium_memcmp(it->password.data(), password.data(), password.size()) == 0) {  // constant-time compare
            id = it->id;
            wipe(it->password);
            items_.erase(it);
            break;
        }
    }
    if (id == 0) {
        id = next_id_++;
    }
    items_.insert(items_.begin(), Item{password, now, id, std::move(action), std::move(shape), strength});
    while (items_.size() > kCapacity) {
        wipe(items_.back().password);
        items_.pop_back();
    }
    return id;
}

bool GenerationHistory::set_action(std::uint64_t id, std::string action) {
    for (Item& item : items_) {
        if (item.id == id) {
            item.action = std::move(action);
            return true;
        }
    }
    return false;
}

void GenerationHistory::expire(std::int64_t now) {
    for (auto it = items_.begin(); it != items_.end();) {
        if (now - it->created_at >= kLifetimeSeconds) {
            wipe(it->password);
            it = items_.erase(it);
        } else {
            ++it;
        }
    }
}

void GenerationHistory::clear() {
    for (Item& item : items_) {
        wipe(item.password);
    }
    items_.clear();
}

}  // namespace vault::core
