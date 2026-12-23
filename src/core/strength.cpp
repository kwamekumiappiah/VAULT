#include "core/strength.h"
#include "core/translatable.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <limits>

namespace vault::core {

namespace {

constexpr int kThisYear = 2026;         // years near it are guessed first
constexpr int kMinYearDistance = 20;    // ... but any year costs at least this many guesses
constexpr std::size_t kMaxPersonalLength = 64;
constexpr std::size_t kMaxBlock = 32;   // longest chunk checked for "abcabc" repeats
constexpr double kMatchCost = 1.0;      // each pattern adds a bit: the attacker must also guess where it goes

// One pattern found in the password: bytes [start, end), worth 2^bits guesses.
struct Match {
    std::size_t start = 0;
    std::size_t end = 0;
    double bits = 0;
    StrengthFinding kind = StrengthFinding::DictionaryWord;
};

bool is_lower(char c) { return c >= 'a' && c <= 'z'; }
bool is_upper(char c) { return c >= 'A' && c <= 'Z'; }
bool is_digit(char c) { return c >= '0' && c <= '9'; }
bool is_continuation(char c) { return (static_cast<unsigned char>(c) & 0xC0) == 0x80; }  // inside a UTF-8 character

char lower_ascii(char c) { return is_upper(c) ? static_cast<char>(c - 'A' + 'a') : c; }

// "p@ssw0rd" -> "password": common letter-for-symbol swaps.
char unleet(char c) {
    switch (c) {
    case '@': case '4': return 'a';
    case '8': return 'b';
    case '(': return 'c';
    case '3': return 'e';
    case '6': case '9': return 'g';
    case '1': case '!': return 'i';
    case '0': return 'o';
    case '$': case '5': return 's';
    case '7': case '+': return 't';
    case '2': return 'z';
    default: return c;
    }
}

// Keyboard keys typed with Shift -> the key itself (US layout).
char unshift(char c) {
    static constexpr std::string_view kShifted = "!@#$%^&*()_+{}|:\"<>?~";
    static constexpr std::string_view kPlain = "1234567890-=[]\\;',./`";
    const std::size_t at = kShifted.find(c);
    return at == std::string_view::npos ? lower_ascii(c) : kPlain[at];
}

// How many different characters of a kind an attacker tries.
double class_size(char c) {
    if (is_lower(c) || is_upper(c)) {
        return 26;
    }
    if (is_digit(c)) {
        return 10;
    }
    if (static_cast<unsigned char>(c) >= 0x80) {
        return 100;
    }
    return 33;
}

// Overwrites the whole buffer (also past its current size), then empties it.
void wipe_buffer(std::string& text) {
    text.resize(text.capacity());
    wipe_secret(text);
}

double log2_of(double guesses) { return std::log2(std::max(1.0, guesses)); }

// Extra guesses for capitals in a word: none, the first letter, all of them, or a mix.
double case_bits(std::string_view word) {
    int upper = 0;
    int lower = 0;
    for (const char c : word) {
        upper += is_upper(c) ? 1 : 0;
        lower += is_lower(c) ? 1 : 0;
    }
    if (upper == 0) {
        return 0;
    }
    if (lower == 0 || (upper == 1 && is_upper(word.front()))) {
        return 1;
    }
    // Which of the letters are capitals: sum of C(n, k) for k up to the smaller count.
    const int n = upper + lower;
    double ways = 0;
    double choose = 1;
    for (int k = 0; k <= std::min(upper, lower); ++k) {
        ways += choose;
        choose = choose * (n - k) / (k + 1);
    }
    return log2_of(ways);
}

// A year 1900-2049 costs about as many guesses as it is far from now.
double year_bits(int year) {
    return log2_of(std::max(std::abs(year - kThisYear), kMinYearDistance));
}

bool valid_date(int day, int month, int year) {
    return month >= 1 && month <= 12 && day >= 1 && day <= 31 && year >= 1900 && year <= 2049;
}

int full_year(int value, std::size_t digits) {
    if (digits == 4) {
        return value;
    }
    return value >= 50 ? 1900 + value : 2000 + value;  // "98" -> 1998, "05" -> 2005
}

// The cheapest reading of three numbers as a date (day/month/year in the usual orders), if any.
bool cheapest_date(const int parts[3], const std::size_t digits[3], double& bits) {
    bool found = false;
    double best = std::numeric_limits<double>::max();
    auto consider = [&](int day, int month, int year_value, std::size_t year_digits) {
        if (year_digits != 2 && year_digits != 4) {
            return;
        }
        const int year = full_year(year_value, year_digits);
        if (valid_date(day, month, year)) {
            best = std::min(best, log2_of(365.0) + year_bits(year));
            found = true;
        }
    };
    if (digits[0] <= 2 && digits[1] <= 2) {
        consider(parts[0], parts[1], parts[2], digits[2]);  // day month year
        consider(parts[1], parts[0], parts[2], digits[2]);  // month day year
    }
    if (digits[1] <= 2 && digits[2] <= 2) {
        consider(parts[2], parts[1], parts[0], digits[0]);  // year month day
    }
    if (found) {
        bits = best;
    }
    return found;
}

// "0512" -> 512 (only called on digits; no copy of the password is made).
int to_number(std::string_view digits) {
    int value = 0;
    for (const char c : digits) {
        value = value * 10 + (c - '0');
    }
    return value;
}

bool all_digits(std::string_view text) {
    return !text.empty() && std::all_of(text.begin(), text.end(), is_digit);
}

void find_sequences(std::string_view lower, std::vector<Match>& out) {
    const std::size_t n = lower.size();
    for (std::size_t i = 0; i + 2 < n; ++i) {
        const char first = lower[i];
        const bool letters = is_lower(first);
        if (!letters && !is_digit(first)) {
            continue;
        }
        const int step = lower[i + 1] - first;
        if (step != 1 && step != -1) {
            continue;
        }
        std::size_t j = i + 1;
        while (j < n && (letters ? is_lower(lower[j]) : is_digit(lower[j])) && lower[j] - lower[j - 1] == step) {
            ++j;
        }
        if (j - i >= 3) {
            const bool obvious = first == 'a' || first == 'z' || first == '0' || first == '1' || first == '9';
            const double base = obvious ? 4 : (letters ? 26 : 10);
            const double guesses = base * static_cast<double>(j - i) * (step < 0 ? 2 : 1);
            out.push_back({i, j, log2_of(guesses), StrengthFinding::Sequence});
        }
    }
}

void find_keyboard_runs(std::string_view password, std::vector<Match>& out) {
    // Rows of a US keyboard, and its columns from top to bottom (1qaz, 2wsx, ...).
    static constexpr std::string_view kPaths[] = {
        "`1234567890-=", "qwertyuiop[]\\", "asdfghjkl;'", "zxcvbnm,./", "1qaz2wsx3edc4rfv5tgb6yhn7ujm8ik,9ol.0p;/"};
    const std::size_t n = password.size();
    for (std::size_t i = 0; i + 2 < n; ++i) {
        const char first = unshift(password[i]);
        for (const std::string_view path : kPaths) {
            const std::size_t at = path.find(first);
            if (at == std::string_view::npos) {
                continue;
            }
            for (const int direction : {1, -1}) {
                std::size_t j = i + 1;
                std::size_t pos = at;
                while (j < n) {
                    const long next = static_cast<long>(pos) + direction;
                    if (next < 0 || next >= static_cast<long>(path.size()) ||
                        path[static_cast<std::size_t>(next)] != unshift(password[j])) {
                        break;
                    }
                    pos = static_cast<std::size_t>(next);
                    ++j;
                }
                if (j - i >= 3) {
                    bool shifted = false;
                    for (std::size_t k = i; k < j; ++k) {
                        shifted = shifted || unshift(password[k]) != lower_ascii(password[k]) || is_upper(password[k]);
                    }
                    // About 47 starting keys, either direction, any length.
                    const double guesses = 47.0 * 2.0 * static_cast<double>(j - i);
                    out.push_back({i, j, log2_of(guesses) + (shifted ? 1 : 0), StrengthFinding::KeyboardPattern});
                }
            }
        }
    }
}

void find_repeats(std::string_view password, std::vector<Match>& out) {
    const std::size_t n = password.size();
    for (std::size_t i = 0; i < n; ++i) {
        // The same character: "aaaa".
        std::size_t j = i + 1;
        while (j < n && password[j] == password[i]) {
            ++j;
        }
        if (j - i >= 3) {
            out.push_back({i, j, log2_of(class_size(password[i]) * static_cast<double>(j - i)), StrengthFinding::Repeat});
        }
        // A chunk repeated: "abcabc".
        for (std::size_t block = 2; block <= kMaxBlock && i + 2 * block <= n; ++block) {
            std::size_t copies = 1;
            while (i + (copies + 1) * block <= n &&
                   password.compare(i + copies * block, block, password, i, block) == 0) {
                ++copies;
            }
            if (copies >= 2) {
                double chunk = 0;
                for (std::size_t k = i; k < i + block; ++k) {
                    chunk += is_continuation(password[k]) ? 0 : std::log2(class_size(password[k]));
                }
                out.push_back({i, i + copies * block, chunk + log2_of(static_cast<double>(copies)), StrengthFinding::Repeat});
            }
        }
    }
}

void find_dates(std::string_view password, std::vector<Match>& out) {
    const std::size_t n = password.size();
    for (std::size_t i = 0; i < n; ++i) {
        // A year on its own: 1900-2049.
        if (i + 4 <= n && all_digits(password.substr(i, 4))) {
            const int year = to_number(password.substr(i, 4));
            if (year >= 1900 && year <= 2049) {
                out.push_back({i, i + 4, year_bits(year), StrengthFinding::Date});
            }
        }
        // Digits only: ddmmyy, mmddyy, yymmdd and the 8-digit forms.
        for (const std::size_t length : {std::size_t{6}, std::size_t{8}}) {
            if (i + length > n || !all_digits(password.substr(i, length))) {
                continue;
            }
            const std::string_view text = password.substr(i, length);
            const std::size_t y = length == 6 ? 2 : 4;
            double bits = 0;
            double best = std::numeric_limits<double>::max();
            // Year last (dd mm y.. / mm dd y..), or year first (y.. mm dd).
            const int last[3] = {to_number(text.substr(0, 2)), to_number(text.substr(2, 2)), to_number(text.substr(4))};
            const std::size_t last_digits[3] = {2, 2, y};
            if (cheapest_date(last, last_digits, bits)) {
                best = std::min(best, bits);
            }
            const int first[3] = {to_number(text.substr(0, y)), to_number(text.substr(y, 2)), to_number(text.substr(y + 2))};
            const std::size_t first_digits[3] = {y, 2, 2};
            if (cheapest_date(first, first_digits, bits)) {
                best = std::min(best, bits);
            }
            if (best < std::numeric_limits<double>::max()) {
                out.push_back({i, i + length, best, StrengthFinding::Date});
            }
        }
        // With separators: 12/05/98, 2026-12-17, 1.2.2000 (the same separator twice).
        for (std::size_t length = 5; length <= 10 && i + length <= n; ++length) {
            const std::string_view text = password.substr(i, length);
            const std::size_t a = text.find_first_of("/-._ ");
            if (a == std::string_view::npos || a == 0) {
                continue;
            }
            const std::size_t b = text.find(text[a], a + 1);
            if (b == std::string_view::npos || b == a + 1 || b + 1 >= length) {
                continue;
            }
            const std::string_view p0 = text.substr(0, a);
            const std::string_view p1 = text.substr(a + 1, b - a - 1);
            const std::string_view p2 = text.substr(b + 1);
            if (!all_digits(p0) || !all_digits(p1) || !all_digits(p2) || p0.size() > 4 || p1.size() > 2 || p2.size() > 4) {
                continue;
            }
            const int parts[3] = {to_number(p0), to_number(p1), to_number(p2)};
            const std::size_t digits[3] = {p0.size(), p1.size(), p2.size()};
            double bits = 0;
            if (cheapest_date(parts, digits, bits)) {
                out.push_back({i, i + length, bits + 1, StrengthFinding::Date});  // + which separator
            }
        }
    }
}

// The words of the personal info: lower case, letters and digits, 3 or more long; web parts left out.
std::unordered_set<std::string> personal_words(const std::vector<std::string>& info) {
    static const std::unordered_set<std::string> kSkip = {"www", "com", "org", "net", "http", "https"};
    std::unordered_set<std::string> words;
    for (const std::string& text : info) {
        std::string word;
        for (std::size_t k = 0; k <= text.size(); ++k) {
            const char c = k < text.size() ? lower_ascii(text[k]) : ' ';
            if (is_lower(c) || is_digit(c)) {
                word += c;
                continue;
            }
            if (word.size() >= 3 && word.size() <= kMaxPersonalLength && kSkip.count(word) == 0) {
                words.insert(word);
            }
            word.clear();
        }
    }
    return words;
}

}  // namespace

std::string hint_for(StrengthFinding finding) {
    switch (finding) {
    case StrengthFinding::CommonPassword:
        return QT_TRANSLATE_NOOP("Text", "This is one of the most used picks, so it is tried first. Choose another, or use the generator.");
    case StrengthFinding::PersonalInfo:
        return QT_TRANSLATE_NOOP("Text", "It contains this credential's name, website or username. Leave those out.");
    case StrengthFinding::DictionaryWord:
        return QT_TRANSLATE_NOOP("Text", "Common words are easy to guess. Add more words, or use the generator.");
    case StrengthFinding::KeyboardPattern:
        return QT_TRANSLATE_NOOP("Text", "Keys next to each other on the keyboard are easy to guess.");
    case StrengthFinding::Sequence:
        return QT_TRANSLATE_NOOP("Text", "Letters or numbers in a row are easy to guess.");
    case StrengthFinding::Repeat:
        return QT_TRANSLATE_NOOP("Text", "Repeated characters or chunks add little strength.");
    case StrengthFinding::Date:
        return QT_TRANSLATE_NOOP("Text", "Dates and years are easy to guess.");
    case StrengthFinding::TooShort:
        return QT_TRANSLATE_NOOP("Text", "Use at least 12 characters.");
    }
    return {};
}

std::string strength_hint(const StrengthReport& report) {
    const bool strong = report.strength >= Strength::Strong;
    if (!report.findings.empty()) {
        const StrengthFinding first = report.findings.front();
        // A strong password made of words (a passphrase) needs no nagging; its own words always matter.
        if (!strong || first == StrengthFinding::PersonalInfo) {
            return hint_for(first);
        }
        return {};
    }
    if (report.strength <= Strength::Fair && report.guesses_log2 > 0) {
        return QT_TRANSLATE_NOOP("Text", "Make it longer, or use the generator.");
    }
    return {};
}

std::vector<std::string> parse_ranked_list(std::string_view text) {
    std::vector<std::string> lines;
    std::size_t start = 0;
    while (start < text.size()) {
        std::size_t end = text.find('\n', start);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        std::string_view line = text.substr(start, end - start);
        while (!line.empty() && std::isspace(static_cast<unsigned char>(line.back()))) {
            line.remove_suffix(1);
        }
        while (!line.empty() && std::isspace(static_cast<unsigned char>(line.front()))) {
            line.remove_prefix(1);
        }
        if (!line.empty()) {
            std::string entry(line);
            std::transform(entry.begin(), entry.end(), entry.begin(), lower_ascii);
            lines.push_back(std::move(entry));
        }
        start = end + 1;
    }
    return lines;
}

PasswordScorer::PasswordScorer(const std::vector<std::string>& common_passwords,
                               const std::vector<std::string>& dictionary_words) {
    int rank = 0;
    for (const std::string& entry : common_passwords) {
        ++rank;
        if (entry.size() >= 3 && common_.emplace(entry, rank).second) {  // the first (most common) rank wins
            longest_common_ = std::max(longest_common_, entry.size());
        }
    }
    for (const std::string& word : dictionary_words) {
        if (word.size() >= 4) {
            words_.insert(word);
            longest_word_ = std::max(longest_word_, word.size());
        }
    }
}

StrengthReport PasswordScorer::score(std::string_view password, const std::vector<std::string>& personal_info) const {
    StrengthReport report;
    const std::size_t n = password.size();
    if (n == 0) {
        return report;
    }

    // The size of the pool an attacker tries for each plain character.
    bool lower = false, upper = false, digit = false, symbol = false, other = false;
    std::size_t characters = 0;
    for (const char c : password) {
        lower = lower || is_lower(c);
        upper = upper || is_upper(c);
        digit = digit || is_digit(c);
        other = other || static_cast<unsigned char>(c) >= 0x80;
        symbol = symbol || (!is_lower(c) && !is_upper(c) && !is_digit(c) && static_cast<unsigned char>(c) < 0x80);
        characters += is_continuation(c) ? 0 : 1;
    }
    const double pool = (lower ? 26 : 0) + (upper ? 26 : 0) + (digit ? 10 : 0) + (symbol ? 33 : 0) + (other ? 100 : 0);
    const double char_bits = std::log2(std::max(pool, 10.0));

    std::vector<Match> matches;
    // Two lower-case copies: as typed, and with symbols read back as letters ("p@ssw0rd").
    std::string plain(password);
    std::transform(plain.begin(), plain.end(), plain.begin(), lower_ascii);
    std::string swapped(plain);
    std::transform(swapped.begin(), swapped.end(), swapped.begin(), unleet);

    // Words: common passwords, dictionary words, the credential's own words.
    const std::unordered_set<std::string> personal = personal_words(personal_info);
    const std::size_t longest = std::max({longest_common_, longest_word_, kMaxPersonalLength});
    std::string key;
    key.reserve(longest + 1);  // one buffer for every piece looked up, wiped at the end
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t length = 3; length <= longest && i + length <= n; ++length) {
            const std::string_view original = password.substr(i, length);
            const double capitals = case_bits(original);
            for (int variant = 0; variant < 2; ++variant) {
                const std::string& source = variant == 0 ? plain : swapped;
                if (variant == 1 && source.compare(i, length, plain, i, length) == 0) {
                    continue;  // nothing was swapped in this piece
                }
                double swaps = 0;
                if (variant == 1) {
                    for (std::size_t k = i; k < i + length; ++k) {
                        swaps += swapped[k] != plain[k] ? 1 : 0;
                    }
                }
                key.assign(source, i, length);
                if (length <= longest_common_) {
                    const auto found = common_.find(key);
                    if (found != common_.end()) {
                        matches.push_back({i, i + length, log2_of(found->second) + capitals + swaps,
                                           StrengthFinding::CommonPassword});
                    }
                }
                if (length >= 4 && length <= longest_word_ && words_.count(key) != 0) {
                    matches.push_back({i, i + length, log2_of(static_cast<double>(words_.size())) + capitals + swaps,
                                       StrengthFinding::DictionaryWord});
                }
                if (personal.count(key) != 0) {
                    matches.push_back({i, i + length, 1 + capitals + swaps, StrengthFinding::PersonalInfo});
                }
            }
        }
    }
    find_sequences(plain, matches);
    find_keyboard_runs(password, matches);
    find_repeats(password, matches);
    find_dates(password, matches);

    // The cheapest way to build the whole password: best[k] = fewest bits for its first k bytes.
    std::vector<double> best(n + 1, std::numeric_limits<double>::max());
    std::vector<int> used(n + 1, -1);  // the match ending at k on the cheapest path (-1 = a plain character)
    best[0] = 0;
    std::vector<std::vector<int>> ending(n + 1);
    for (std::size_t m = 0; m < matches.size(); ++m) {
        ending[matches[m].end].push_back(static_cast<int>(m));
    }
    for (std::size_t k = 1; k <= n; ++k) {
        best[k] = best[k - 1] + (is_continuation(password[k - 1]) ? 0 : char_bits);
        for (const int m : ending[k]) {
            const Match& match = matches[static_cast<std::size_t>(m)];
            const double cost = best[match.start] + match.bits + kMatchCost;
            if (cost < best[k]) {
                best[k] = cost;
                used[k] = m;
            }
        }
    }
    report.guesses_log2 = best[n];
    report.strength = strength_for(report.guesses_log2);

    // What the cheapest path used: each kind once, the one covering most of the password first
    // (ties: the more serious kind); "too short" last.
    constexpr std::size_t kKinds = static_cast<std::size_t>(StrengthFinding::TooShort) + 1;
    std::size_t covered[kKinds] = {};
    for (std::size_t k = n; k > 0;) {
        if (used[k] < 0) {
            --k;
            continue;
        }
        const Match& match = matches[static_cast<std::size_t>(used[k])];
        const auto kind = match.kind;
        if (covered[static_cast<std::size_t>(kind)] == 0) {
            report.findings.push_back(kind);
        }
        covered[static_cast<std::size_t>(kind)] += match.end - match.start;
        k = match.start;
    }
    std::sort(report.findings.begin(), report.findings.end(), [&](StrengthFinding a, StrengthFinding b) {
        const std::size_t ca = covered[static_cast<std::size_t>(a)];
        const std::size_t cb = covered[static_cast<std::size_t>(b)];
        return ca != cb ? ca > cb : a < b;
    });
    if (characters < kRecommendedLength) {
        report.findings.push_back(StrengthFinding::TooShort);
    }

    wipe_buffer(key);
    wipe_buffer(plain);
    wipe_buffer(swapped);
    return report;
}

}  // namespace vault::core
