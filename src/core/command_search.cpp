#include "core/command_search.h"

#include <algorithm>
#include <optional>

#include "core/search.h"

namespace vault::core {

namespace {

constexpr int kKinds = 6;  // MatchKind values

// The words of `typed`, folded, split at spaces.
std::vector<std::u32string> words_of(const std::string& typed) {
    std::vector<std::u32string> words;
    std::u32string word;
    for (const char32_t c : fold(typed)) {
        if (c == U' ' || c == U'\t' || c == U'\n' || c == U'\r') {
            if (!word.empty()) {
                words.push_back(word);
                word.clear();
            }
        } else {
            word.push_back(c);
        }
    }
    if (!word.empty()) {
        words.push_back(word);
    }
    return words;
}

}  // namespace

std::vector<CommandMatch> search_commands(const std::vector<Command>& commands, const std::string& typed) {
    const std::vector<std::u32string> words = words_of(typed);
    std::vector<CommandMatch> found;
    if (words.empty()) {
        return found;
    }
    for (std::size_t i = 0; i < commands.size(); ++i) {
        const Command& command = commands[i];
        CommandMatch match;
        match.index = i;
        bool all = true;
        for (const std::u32string& word : words) {
            // The best place for this word: name (rank 0), keywords (1), detail (2).
            std::optional<int> best;
            if (const std::optional<TextMatch> name = match_text(command.name, word)) {
                best = static_cast<int>(name->kind);
                match.marks.insert(match.marks.end(), name->ranges.begin(), name->ranges.end());
            }
            if (const std::optional<TextMatch> key = match_text(command.keywords, word)) {
                const int score = kKinds + static_cast<int>(key->kind);
                best = best ? std::min(*best, score) : score;
            }
            if (const std::optional<TextMatch> detail = match_text(command.detail, word)) {
                const int score = 2 * kKinds + static_cast<int>(detail->kind);
                best = best ? std::min(*best, score) : score;
            }
            if (!best) {
                all = false;
                break;
            }
            match.score += *best;
        }
        if (all) {
            std::sort(match.marks.begin(), match.marks.end());
            // Overlapping marks (two words in the same letters) merged into one.
            std::vector<std::pair<std::size_t, std::size_t>> merged;
            for (const auto& range : match.marks) {
                if (!merged.empty() && range.first <= merged.back().second) {
                    merged.back().second = std::max(merged.back().second, range.second);
                } else {
                    merged.push_back(range);
                }
            }
            match.marks = std::move(merged);
            found.push_back(std::move(match));
        }
    }
    std::stable_sort(found.begin(), found.end(),
                     [](const CommandMatch& a, const CommandMatch& b) { return a.score < b.score; });
    return found;
}

}  // namespace vault::core
