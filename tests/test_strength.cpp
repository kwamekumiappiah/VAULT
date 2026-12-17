// Strength scoring (M10). All passwords here are synthetic samples, never real ones.
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "check.h"
#include "core/password_generator.h"
#include "core/strength.h"

using vault::core::hint_for;
using vault::core::parse_ranked_list;
using vault::core::parse_word_list;
using vault::core::PasswordScorer;
using vault::core::Strength;
using vault::core::StrengthFinding;
using vault::core::StrengthReport;
using vault::core::strength_hint;

namespace {

std::string read_file(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

bool has(const StrengthReport& report, StrengthFinding finding) {
    return std::find(report.findings.begin(), report.findings.end(), finding) != report.findings.end();
}

}  // namespace

int main() {
    const std::string lists = std::string(VAULT_SOURCE_DIR) + "/resources/wordlists/";
    const std::vector<std::string> common = parse_ranked_list(read_file(lists + "common_passwords_10k.txt"));
    const std::vector<std::string> words = parse_word_list(read_file(lists + "eff_large_wordlist.txt"));
    CHECK(common.size() == 10001);
    CHECK(common.front() == "password");
    CHECK(words.size() > 7000);
    const PasswordScorer scorer(common, words);

    // --- The list reader ---
    {
        const std::vector<std::string> parsed = parse_ranked_list("  Alpha \r\n\nbeta\n  \nGAMMA");
        CHECK(parsed.size() == 3);
        CHECK(parsed[0] == "alpha");
        CHECK(parsed[2] == "gamma");
    }

    // --- Nothing typed ---
    {
        const StrengthReport empty = scorer.score("");
        CHECK(empty.guesses_log2 == 0);
        CHECK(empty.strength == Strength::Weak);
        CHECK(empty.findings.empty());
        CHECK(strength_hint(empty).empty());
    }

    // --- Weak passwords are found weak, for the right reason ---
    {
        const StrengthReport a = scorer.score("password");
        CHECK(a.strength == Strength::Weak);
        CHECK(a.findings.front() == StrengthFinding::CommonPassword);

        const StrengthReport b = scorer.score("Password123!");  // the old estimate said "Strong"
        CHECK(b.strength == Strength::Weak);
        CHECK(b.findings.front() == StrengthFinding::CommonPassword);

        const StrengthReport c = scorer.score("p@ssw0rd");  // symbols for letters
        CHECK(c.strength == Strength::Weak);
        CHECK(has(c, StrengthFinding::CommonPassword));

        const StrengthReport d = scorer.score("zxcvbnm,./");
        CHECK(d.strength <= Strength::Fair);
        CHECK(has(d, StrengthFinding::KeyboardPattern) || has(d, StrengthFinding::CommonPassword));

        const StrengthReport e = scorer.score("1qaz2wsx!QAZ");
        CHECK(e.strength <= Strength::Fair);
        CHECK(has(e, StrengthFinding::KeyboardPattern) || has(e, StrengthFinding::CommonPassword));

        const StrengthReport f = scorer.score("aaaaaaaaaaaaaaaa");  // 16 characters, still weak
        CHECK(f.strength == Strength::Weak);
        CHECK(has(f, StrengthFinding::Repeat));

        const StrengthReport g = scorer.score("xkqmxkqmxkqmxkqm");
        CHECK(g.strength <= Strength::Fair);
        CHECK(has(g, StrengthFinding::Repeat));

        const StrengthReport h = scorer.score("lmnopqrstu");
        CHECK(h.strength == Strength::Weak);
        CHECK(has(h, StrengthFinding::Sequence));

        const StrengthReport i = scorer.score("19991231");
        CHECK(i.strength == Strength::Weak);
        CHECK(i.findings.front() == StrengthFinding::Date);  // the whole date, not the "123" inside it

        const StrengthReport j = scorer.score("17/12/2026");
        CHECK(j.strength == Strength::Weak);
        CHECK(has(j, StrengthFinding::Date));

        const StrengthReport k = scorer.score("Synthflix2024", {"Synthflix", "demo.user@example.com", "https://synthflix.example"});
        CHECK(k.strength == Strength::Weak);
        CHECK(k.findings.front() == StrengthFinding::PersonalInfo);
        const StrengthReport k2 = scorer.score("Synthflix2024");  // the same without the credential's words
        CHECK(k2.guesses_log2 > k.guesses_log2);

        const StrengthReport l = scorer.score("abc");
        CHECK(l.strength == Strength::Weak);
        CHECK(has(l, StrengthFinding::TooShort));
    }

    // --- Strong passwords stay strong ---
    {
        const StrengthReport random16 = scorer.score("Xk9#mQ2$vL7pWz4!");
        CHECK(random16.strength >= Strength::VeryStrong);
        CHECK(strength_hint(random16).empty());

        const StrengthReport random24 = scorer.score("tR8!vQ#2mZp$7Lw@9Xs^4Kd&");
        CHECK(random24.strength == Strength::Excellent);

        const StrengthReport phrase = scorer.score("lunar-copper-garden-ripple-velvet");  // words, but many
        CHECK(phrase.strength >= Strength::Strong);
        CHECK(has(phrase, StrengthFinding::DictionaryWord));
        CHECK(strength_hint(phrase).empty());  // a strong passphrase isn't nagged about its words
    }

    // --- Ordering: more guessable means fewer bits ---
    {
        CHECK(scorer.score("password").guesses_log2 < scorer.score("Xk9#mQ2$").guesses_log2);
        CHECK(scorer.score("qwertyuiop").guesses_log2 < scorer.score("qpwoeiruty").guesses_log2);
        CHECK(scorer.score("Xk9#mQ2$vL7p").guesses_log2 < scorer.score("Xk9#mQ2$vL7pWz4!").guesses_log2);
    }

    // --- Hints are fixed sentences: never any part of the password ---
    {
        const std::vector<std::string> samples = {
            "password", "Password123!", "p@ssw0rd", "zxcvbnm,./", "aaaaaaaaaaaaaaaa", "xkqmxkqmxkqmxkqm",
            "lmnopqrstu", "19991231", "17/12/2026", "Synthflix2024", "abc", "Xk9#mQ2$", "correcthorse"};
        for (const std::string& sample : samples) {
            const StrengthReport report = scorer.score(sample, {"Synthflix"});
            const std::string hint = strength_hint(report);
            if (!report.findings.empty() && !hint.empty()) {
                CHECK(hint == hint_for(report.findings.front()));  // chosen from the table, not built
            }
            CHECK(hint.find(sample) == std::string::npos);
        }
        for (int f = 0; f <= static_cast<int>(StrengthFinding::TooShort); ++f) {
            CHECK(!hint_for(static_cast<StrengthFinding>(f)).empty());
        }
    }

    // --- Edge cases ---
    {
        CHECK(scorer.score("a").strength == Strength::Weak);
        const StrengthReport accents = scorer.score("\xC3\xA9t\xC3\xA9-\xC3\xB1o\xC3\xB1o-caf\xC3\xA9-9Q!");
        CHECK(accents.guesses_log2 > 0);
        const PasswordScorer bare({}, {});  // no lists: patterns still work
        CHECK(bare.score("qwertyuiop").strength == Strength::Weak);
        CHECK(bare.score("password").guesses_log2 > scorer.score("password").guesses_log2);
    }

    // --- Fast enough to run on every key press ---
    {
        std::string longest;
        for (int k = 0; k < 16; ++k) {
            longest += "Xk9#mQ2$vL7pWz4!";  // 256 characters
        }
        const auto start = std::chrono::steady_clock::now();
        const StrengthReport report = scorer.score(longest, {"Synthflix", "demo.user@example.com"});
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
        CHECK(report.findings.empty() || report.findings.front() == StrengthFinding::Repeat);  // it repeats a chunk
        std::cout << "256 characters scored in " << ms << " ms\n";
        CHECK(ms < 200);
    }

    return vault::test::result();
}
