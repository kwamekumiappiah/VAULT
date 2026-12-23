#include "core/search.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <optional>

namespace vault::core {

namespace {

// Accented Latin letters -> their base letter, one letter for one, so positions stay the same.
// '*' = keep as it is (×, ÷, Þ, þ).
constexpr const char* kLatin1 =  // U+00C0 .. U+00FF
    "aaaaaaaceeeeiiiidnooooo*ouuuuy*s"
    "aaaaaaaceeeeiiiidnooooo*ouuuuy*y";
constexpr const char* kLatinExtA =  // U+0100 .. U+017F
    "aaaaaaccccccccddddeeeeeeeeeegggggggghhhhiiiiiiiiiiiijjkkklllllll"
    "lllnnnnnnnnnoooooooorrrrrrssssssssttttttuuuuuuuuuuuuwwyyyzzzzzzs";

char32_t fold_char(char32_t c) {
    if (c >= U'A' && c <= U'Z') {
        return c + 32;
    }
    if (c >= 0xC0 && c <= 0xFF && kLatin1[c - 0xC0] != '*') {
        return static_cast<char32_t>(kLatin1[c - 0xC0]);
    }
    if (c >= 0x100 && c <= 0x17F) {
        return static_cast<char32_t>(kLatinExtA[c - 0x100]);
    }
    if ((c >= 0x391 && c <= 0x3A9) || (c >= 0x410 && c <= 0x42F)) {  // Greek and Cyrillic capitals
        return c + 32;
    }
    return c;
}

// One folded letter and where it came from in the original UTF-8 text.
struct FoldedText {
    std::u32string text;
    std::vector<std::size_t> from;  // byte where each letter starts
    std::vector<std::size_t> to;    // byte after it
    std::vector<bool> word_start;   // a word starts here (after a space or symbol, or a capital after a small letter)
};

bool is_word_char(char32_t c) {
    return (c >= U'0' && c <= U'9') || (c >= U'a' && c <= U'z') || (c >= U'A' && c <= U'Z') || c >= 0x80;
}

// Decodes UTF-8 (a broken byte counts as one letter of its own) and folds it.
FoldedText fold_text(const std::string& text) {
    FoldedText out;
    char32_t previous = 0;
    std::size_t i = 0;
    while (i < text.size()) {
        const auto byte = static_cast<unsigned char>(text[i]);
        std::size_t length = 1;
        char32_t c = 0xFFFD;
        if (byte < 0x80) {
            c = byte;
        } else if ((byte >> 5) == 0x6) {
            length = 2;
            c = byte & 0x1F;
        } else if ((byte >> 4) == 0xE) {
            length = 3;
            c = byte & 0x0F;
        } else if ((byte >> 3) == 0x1E) {
            length = 4;
            c = byte & 0x07;
        }
        if (length > 1) {
            bool ok = i + length <= text.size();
            for (std::size_t k = 1; ok && k < length; ++k) {
                const auto next = static_cast<unsigned char>(text[i + k]);
                ok = (next & 0xC0) == 0x80;
                c = (c << 6) | (next & 0x3F);
            }
            if (!ok) {
                length = 1;
                c = 0xFFFD;
            }
        }
        const bool word = is_word_char(c);
        const bool camel = previous >= U'a' && previous <= U'z' && c >= U'A' && c <= U'Z';
        out.text.push_back(fold_char(c));
        out.from.push_back(i);
        out.to.push_back(i + length);
        out.word_start.push_back(word && (!is_word_char(previous) || camel));
        previous = c;
        i += length;
    }
    return out;
}

bool starts_with(const std::u32string& text, const std::u32string& start) {
    return text.size() >= start.size() && std::equal(start.begin(), start.end(), text.begin());
}

// Edit distance with swapped neighbours counting as one change ("netlfix" -> "netflix" = 1).
std::size_t edit_distance(const std::u32string& a, const std::u32string& b) {
    const std::size_t n = a.size();
    const std::size_t m = b.size();
    std::vector<std::vector<std::size_t>> d(n + 1, std::vector<std::size_t>(m + 1, 0));
    for (std::size_t i = 0; i <= n; ++i) {
        d[i][0] = i;
    }
    for (std::size_t j = 0; j <= m; ++j) {
        d[0][j] = j;
    }
    for (std::size_t i = 1; i <= n; ++i) {
        for (std::size_t j = 1; j <= m; ++j) {
            const std::size_t cost = a[i - 1] == b[j - 1] ? 0 : 1;
            d[i][j] = std::min({d[i - 1][j] + 1, d[i][j - 1] + 1, d[i - 1][j - 1] + cost});
            if (i > 1 && j > 1 && a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1]) {
                d[i][j] = std::min(d[i][j], d[i - 2][j - 2] + 1);
            }
        }
    }
    return d[n][m];
}

std::size_t typos_allowed(std::size_t length) {
    return length >= 8 ? 2 : (length >= 4 ? 1 : 0);
}

struct WordMatch {
    MatchKind kind = MatchKind::Exact;
    std::vector<std::pair<std::size_t, std::size_t>> ranges;  // bytes in the original text
};

// The letters [first, last) of `text` as one byte range.
std::pair<std::size_t, std::size_t> bytes(const FoldedText& text, std::size_t first, std::size_t last) {
    return {text.from[first], text.to[last - 1]};
}

std::optional<WordMatch> match_word(const FoldedText& field, const std::u32string& word) {
    const std::u32string& text = field.text;
    if (word.empty() || text.empty()) {
        return std::nullopt;
    }
    if (text == word) {
        return WordMatch{MatchKind::Exact, {bytes(field, 0, text.size())}};
    }
    if (starts_with(text, word)) {
        return WordMatch{MatchKind::Prefix, {bytes(field, 0, word.size())}};
    }
    // The start of a later word.
    for (std::size_t at = 1; at + word.size() <= text.size(); ++at) {
        if (field.word_start[at] && text.compare(at, word.size(), word) == 0) {
            return WordMatch{MatchKind::WordStart, {bytes(field, at, at + word.size())}};
        }
    }
    // Initials: "db" = Demo Bank, from the first word on.
    if (word.size() >= 2) {
        std::vector<std::size_t> starts;
        for (std::size_t at = 0; at < text.size() && starts.size() < word.size(); ++at) {
            if (field.word_start[at]) {
                starts.push_back(at);
            }
        }
        bool initials = starts.size() == word.size();
        for (std::size_t k = 0; initials && k < word.size(); ++k) {
            initials = text[starts[k]] == word[k];
        }
        if (initials) {
            WordMatch match{MatchKind::Initials, {}};
            for (std::size_t at : starts) {
                match.ranges.push_back(bytes(field, at, at + 1));
            }
            return match;
        }
    }
    // Anywhere (one letter alone would match nearly everything).
    if (word.size() >= 2) {
        const std::size_t at = text.find(word);
        if (at != std::u32string::npos) {
            return WordMatch{MatchKind::Contains, {bytes(field, at, at + word.size())}};
        }
    }
    // A near miss against one of the field's words, or the start of one while still typing.
    const std::size_t allowed = typos_allowed(word.size());
    if (allowed > 0) {
        std::size_t at = 0;
        while (at < text.size()) {
            if (!is_word_char(text[at])) {
                ++at;
                continue;
            }
            std::size_t end = at;
            while (end < text.size() && is_word_char(text[end])) {
                ++end;
            }
            const std::u32string candidate = text.substr(at, end - at);
            // The whole word ("netflx" ~ "netflix"), or its start while still typing ("netfl" ~ "netflix").
            const bool whole = edit_distance(word, candidate) <= allowed;
            const bool start = candidate.size() > word.size() &&
                               edit_distance(word, candidate.substr(0, word.size())) <= allowed;
            if (whole || start) {
                return WordMatch{MatchKind::Fuzzy, {bytes(field, at, end)}};
            }
            at = end;
        }
    }
    return std::nullopt;
}

constexpr int kKinds = 6;  // MatchKind values: field rank weighs more than any kind

int word_score(SearchField field, MatchKind kind) {
    return static_cast<int>(field) * kKinds + static_cast<int>(kind);
}

bool any_starts_with(const std::vector<std::string>& values, const std::u32string& start) {
    return std::any_of(values.begin(), values.end(),
                       [&start](const std::string& value) { return starts_with(fold(value), start); });
}

}  // namespace

std::u32string fold(const std::string& text) {
    return fold_text(text).text;
}

std::optional<TextMatch> match_text(const std::string& text, const std::u32string& word) {
    const std::optional<WordMatch> found = match_word(fold_text(text), word);
    if (!found) {
        return std::nullopt;
    }
    return TextMatch{found->kind, found->ranges};
}

bool operator==(const PasswordFlags& a, const PasswordFlags& b) {
    return a.weak == b.weak && a.fair == b.fair && a.reused == b.reused;
}

bool operator!=(const PasswordFlags& a, const PasswordFlags& b) {
    return !(a == b);
}

bool SearchQuery::empty() const {
    return words.empty() && excluded.empty() && tags.empty() && categories.empty() && sites.empty() && users.empty() &&
           !favorites_only && !without_password && !without_website && !without_category && !weak_only &&
           !fair_only && !reused_only && !old_only && updated == UpdatedWithin::Any;
}

namespace {

std::optional<SearchField> field_named(const std::u32string& name) {
    if (name == U"title") return SearchField::Title;
    if (name == U"description" || name == U"desc") return SearchField::Subtitle;
    if (name == U"website" || name == U"site" || name == U"url" || name == U"web") return SearchField::Website;
    if (name == U"username" || name == U"user") return SearchField::Username;
    if (name == U"tags" || name == U"tag") return SearchField::Tags;
    if (name == U"category" || name == U"cat") return SearchField::Category;
    if (name == U"notes" || name == U"note") return SearchField::Notes;
    return std::nullopt;
}

}  // namespace

namespace {

// The values of a filter: "a,b" or "\"road trip\",work" -> {a, b} / {road trip, work}, folded.
std::vector<std::u32string> filter_values(const std::u32string& raw) {
    std::vector<std::u32string> values;
    std::u32string current;
    bool quoted = false;
    for (char32_t c : raw) {
        if (c == U'"') {
            quoted = !quoted;
        } else if (c == U',' && !quoted) {
            if (!current.empty()) {
                values.push_back(current);
            }
            current.clear();
        } else {
            current += c;
        }
    }
    if (!current.empty()) {
        values.push_back(current);
    }
    return values;
}

}  // namespace

std::vector<std::string> search_tokens(const std::string& text) {
    std::vector<std::string> tokens;
    std::size_t i = 0;
    while (i < text.size()) {
        while (i < text.size() && (text[i] == ' ' || text[i] == '\t')) {
            ++i;
        }
        std::size_t end = i;
        bool quoted = false;
        while (end < text.size() && (quoted || (text[end] != ' ' && text[end] != '\t'))) {
            if (text[end] == '"') {
                quoted = !quoted;  // spaces inside quotes belong to the token
            }
            ++end;
        }
        if (end > i) {
            tokens.push_back(text.substr(i, end - i));
        }
        i = end;
    }
    return tokens;
}

namespace {

// The filter key of a token ("tag" for tag:work, "category" counted as "cat"), or "" for a word.
std::string token_key(const std::string& token) {
    const std::size_t colon = token.find(':');
    if (colon == std::string::npos || colon == 0 || token[0] == '"') {
        return {};
    }
    std::string key;
    for (std::size_t i = 0; i < colon; ++i) {
        key += static_cast<char>(std::tolower(static_cast<unsigned char>(token[i])));
    }
    if (key == "category") {
        key = "cat";
    } else if (key == "username") {
        key = "user";
    }
    return key;
}

std::string lower_ascii(std::string text) {
    for (char& c : text) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return text;
}

std::string quote_if_needed(const std::string& value) {
    return value.find_first_of(" \t,\"") == std::string::npos ? value : "\"" + value + "\"";
}

std::string join_tokens(const std::vector<std::string>& tokens) {
    std::string out;
    for (const std::string& token : tokens) {
        out += (out.empty() ? "" : " ") + token;
    }
    return out;
}

}  // namespace

std::string set_filter(const std::string& text, const std::string& key, const std::vector<std::string>& values,
                       bool joined) {
    const std::string wanted = key == "category" ? "cat" : key;
    std::vector<std::string> kept;
    for (const std::string& token : search_tokens(text)) {
        if (token_key(token) != wanted) {
            kept.push_back(token);
        }
    }
    if (!values.empty()) {
        if (joined) {
            std::string all;
            for (const std::string& value : values) {
                all += (all.empty() ? "" : ",") + quote_if_needed(value);
            }
            kept.push_back(wanted + ":" + all);
        } else {
            for (const std::string& value : values) {
                kept.push_back(wanted + ":" + quote_if_needed(value));
            }
        }
    }
    return join_tokens(kept);
}

std::string without_filters(const std::string& text) {
    std::vector<std::string> kept;
    for (const std::string& token : search_tokens(text)) {
        const SearchQuery one = parse_search(token);
        if (one.words.size() + one.excluded.size() == 1 && one.tags.empty() && one.categories.empty() &&
            one.sites.empty() && one.users.empty() && one.fields.empty() && one.updated == UpdatedWithin::Any && !one.favorites_only &&
            !one.without_password && !one.without_website && !one.without_category && !one.weak_only &&
            !one.fair_only && !one.reused_only && !one.old_only) {
            kept.push_back(token);  // a word (or -word), not a filter
        }
    }
    return join_tokens(kept);
}

std::string set_switch(const std::string& text, const std::string& token, bool on) {
    const std::string wanted = lower_ascii(token);
    const auto same = [&wanted](const std::string& t) {
        const std::string low = lower_ascii(t);
        if (wanted == "is:fav") {
            return low == "is:fav" || low == "is:favorite" || low == "is:favourite";
        }
        if (wanted == "no:website") {
            return low == "no:website" || low == "no:site";
        }
        if (wanted == "no:category") {
            return low == "no:category" || low == "no:cat";
        }
        return low == wanted;
    };
    std::vector<std::string> kept;
    for (const std::string& t : search_tokens(text)) {
        if (!same(t)) {
            kept.push_back(t);
        }
    }
    if (on) {
        kept.push_back(wanted);
    }
    return join_tokens(kept);
}

SearchQuery parse_search(const std::string& text) {
    SearchQuery query;
    for (const std::string& token : search_tokens(text)) {
        const std::u32string folded = fold(token);
        const auto value_after = [&folded](const std::u32string& prefix) -> std::optional<std::u32string> {
            if (folded.size() > prefix.size() && starts_with(folded, prefix)) {
                return folded.substr(prefix.size());
            }
            return std::nullopt;
        };
        if (auto tag = value_after(U"tag:"); tag && !filter_values(*tag).empty()) {
            query.tags.push_back(filter_values(*tag));
        } else if (auto category = value_after(U"cat:"); category && !filter_values(*category).empty()) {
            query.categories.push_back(filter_values(*category));
        } else if (auto longCategory = value_after(U"category:"); longCategory && !filter_values(*longCategory).empty()) {
            query.categories.push_back(filter_values(*longCategory));
        } else if (auto site = value_after(U"site:")) {
            query.sites.push_back(*site);
        } else if (auto user = value_after(U"user:")) {
            query.users.push_back(*user);
        } else if (auto longUser = value_after(U"username:")) {
            query.users.push_back(*longUser);
        } else if (auto updated = value_after(U"updated:")) {
            if (*updated == U"7d") {
                query.updated = UpdatedWithin::Last7Days;
            } else if (*updated == U"30d") {
                query.updated = UpdatedWithin::Last30Days;
            } else if (*updated == U">1y") {
                query.updated = UpdatedWithin::OlderThanYear;
            } else {
                query.words.push_back(folded);  // unknown period: an ordinary word
            }
        } else if (auto where = value_after(U"in:"); where && field_named(*where)) {
            const SearchField field = *field_named(*where);
            if (std::find(query.fields.begin(), query.fields.end(), field) == query.fields.end()) {
                query.fields.push_back(field);
            }
        } else if (folded == U"is:fav" || folded == U"is:favorite" || folded == U"is:favourite") {
            query.favorites_only = true;
        } else if (folded == U"no:password") {
            query.without_password = true;
        } else if (folded == U"no:website" || folded == U"no:site") {
            query.without_website = true;
        } else if (folded == U"no:category" || folded == U"no:cat") {
            query.without_category = true;
        } else if (folded == U"is:weak") {
            query.weak_only = true;
        } else if (folded == U"is:fair") {
            query.fair_only = true;
        } else if (folded == U"is:reused") {
            query.reused_only = true;
        } else if (folded == U"is:old") {
            query.old_only = true;
        } else if (folded.size() > 1 && folded[0] == U'-') {
            query.excluded.push_back(folded.substr(1));
        } else {
            std::u32string word;  // "road trip" in quotes: one word with a space, without the quotes
            for (char32_t c : folded) {
                if (c != U'"') {
                    word += c;
                }
            }
            if (!word.empty()) {
                query.words.push_back(word);
            }
        }
    }
    return query;
}

const SearchHit* SearchResult::hit(SearchField field) const {
    const auto it = std::find_if(hits.begin(), hits.end(), [field](const SearchHit& h) { return h.field == field; });
    return it == hits.end() ? nullptr : &*it;
}

SearchField SearchResult::best_field() const {
    SearchField best = SearchField::Notes;
    for (const SearchHit& h : hits) {
        best = std::min(best, h.field);
    }
    return best;
}

bool SearchQuery::searches(SearchField field) const {
    return fields.empty() || std::find(fields.begin(), fields.end(), field) != fields.end();
}

const char* field_name(SearchField field) {
    switch (field) {
    case SearchField::Title:    return "title";
    case SearchField::Subtitle: return "description";
    case SearchField::Website:  return "website";
    case SearchField::Username: return "username";
    case SearchField::Tags:     return "tags";
    case SearchField::Category: return "category";
    case SearchField::Notes:    return "notes";
    }
    return "";
}

std::vector<SearchGroup> group_by_field(const std::vector<RankedEntry>& ranked) {
    std::vector<SearchGroup> groups;
    for (int f = static_cast<int>(SearchField::Title); f <= static_cast<int>(SearchField::Notes); ++f) {
        SearchGroup group;
        group.field = static_cast<SearchField>(f);
        for (const RankedEntry& entry : ranked) {
            const auto& in = entry.result.found_in;
            if (std::find(in.begin(), in.end(), group.field) != in.end()) {
                group.entries.push_back(entry);
            }
        }
        if (!group.entries.empty()) {
            groups.push_back(std::move(group));
        }
    }
    return groups;
}

SearchResult search_entry(const Entry& entry, const SearchQuery& query, const std::string& category_name) {
    SearchResult result;
    // Filters first: all must hold.
    if ((query.favorites_only && !entry.favorite) || (query.without_password && entry.has_password) ||
        (query.without_website && !entry.url.empty()) || (query.without_category && entry.category_id)) {
        return result;
    }
    if (query.uses_password_flags()) {  // what the password check found (nothing yet: no match)
        const PasswordFlags* flags = query.password_flags.get();
        if (flags == nullptr || (query.weak_only && flags->weak.count(entry.id) == 0) ||
            (query.fair_only && flags->fair.count(entry.id) == 0) ||
            (query.reused_only && flags->reused.count(entry.id) == 0)) {
            return result;
        }
    }
    if (query.old_only && (query.now <= 0 || !password_is_old(entry, query.now))) {
        return result;
    }
    int filterHits = 0;  // chosen tags / categories it has: more of them ranks it higher
    for (const auto& either : query.tags) {  // at least one of these tags
        const auto has = std::count_if(either.begin(), either.end(), [&entry](const std::u32string& tag) {
            return any_starts_with(entry.tags, tag);
        });
        if (has == 0) {
            return result;
        }
        filterHits += static_cast<int>(has);
    }
    for (const auto& either : query.categories) {  // one of these categories
        const std::u32string name = fold(category_name);
        const auto has = std::count_if(either.begin(), either.end(), [&name](const std::u32string& category) {
            return starts_with(name, category);
        });
        if (!entry.category_id || has == 0) {
            return result;
        }
        filterHits += 1;  // it is in one category, however many names fit it
    }
    if (query.now > 0 && query.updated != UpdatedWithin::Any) {
        constexpr std::int64_t kDay = 24 * 60 * 60;
        const std::int64_t age = query.now - entry.updated_at;
        const bool keep = query.updated == UpdatedWithin::Last7Days    ? age <= 7 * kDay
                          : query.updated == UpdatedWithin::Last30Days ? age <= 30 * kDay
                                                                       : age > 365 * kDay;
        if (!keep) {
            return result;
        }
    }
    for (const std::u32string& user : query.users) {
        if (fold(entry.username).find(user) == std::u32string::npos) {
            return result;
        }
    }
    for (const std::u32string& site : query.sites) {
        if (fold(entry.url).find(site) == std::u32string::npos) {
            return result;
        }
    }

    // Every word must be found somewhere; each counts by the best place it was found.
    struct Field {
        SearchField id;
        const std::string* text;
    };
    std::vector<Field> fields = {
        {SearchField::Title, &entry.title},       {SearchField::Subtitle, &entry.subtitle},
        {SearchField::Website, &entry.url},       {SearchField::Username, &entry.username},
        {SearchField::Category, &category_name},  {SearchField::Notes, &entry.notes},
    };
    std::vector<FoldedText> folded;
    folded.reserve(fields.size());
    for (const Field& field : fields) {
        folded.push_back(fold_text(*field.text));
    }
    std::vector<FoldedText> tags;
    for (const std::string& tag : entry.tags) {
        tags.push_back(fold_text(tag));
    }

    const auto add_ranges = [&result](SearchField field, const std::vector<std::pair<std::size_t, std::size_t>>& ranges) {
        auto it = std::find_if(result.hits.begin(), result.hits.end(), [field](const SearchHit& h) { return h.field == field; });
        if (it == result.hits.end()) {
            result.hits.push_back({field, {}});
            it = result.hits.end() - 1;
        }
        it->ranges.insert(it->ranges.end(), ranges.begin(), ranges.end());
    };

    int score = 0;
    for (const std::u32string& word : query.words) {
        std::optional<int> best;
        SearchField bestField = SearchField::Title;
        std::vector<std::pair<std::size_t, std::size_t>> bestRanges;
        const auto consider = [&](SearchField field, const std::optional<WordMatch>& match) {
            if (match && query.searches(field)) {
                if (std::find(result.found_in.begin(), result.found_in.end(), field) == result.found_in.end()) {
                    result.found_in.push_back(field);
                }
                const int s = word_score(field, match->kind);
                if (!best || s < *best) {
                    best = s;
                    bestField = field;
                    bestRanges = match->ranges;
                }
            }
        };
        for (std::size_t f = 0; f < fields.size(); ++f) {
            consider(fields[f].id, match_word(folded[f], word));
        }
        for (const FoldedText& tag : tags) {
            // Tag ranges are not shown (tags are pills), so only the score matters.
            if (auto match = match_word(tag, word)) {
                match->ranges.clear();
                consider(SearchField::Tags, match);
            }
        }
        if (!best) {
            return SearchResult{};  // this word is nowhere: no match
        }
        score += *best;
        add_ranges(bestField, bestRanges);
    }

    // -word: a clear match (not a near miss or initials) in any searched field drops the entry.
    for (const std::u32string& word : query.excluded) {
        const auto clear = [](const std::optional<WordMatch>& match) {
            return match && match->kind != MatchKind::Fuzzy && match->kind != MatchKind::Initials;
        };
        for (std::size_t f = 0; f < fields.size(); ++f) {
            if (query.searches(fields[f].id) && clear(match_word(folded[f], word))) {
                return SearchResult{};
            }
        }
        if (query.searches(SearchField::Tags)) {
            for (const FoldedText& tag : tags) {
                if (clear(match_word(tag, word))) {
                    return SearchResult{};
                }
            }
        }
    }

    // The whole phrase at the start of the title ranks above the same words scattered.
    if (query.words.size() > 1) {
        std::u32string phrase;
        for (const std::u32string& word : query.words) {
            phrase += (phrase.empty() ? U"" : U" ") + word;
        }
        const std::u32string& title = folded[0].text;
        if (title == phrase) {
            score -= 2;
        } else if (starts_with(title, phrase)) {
            score -= 1;
        }
    }
    result.matched = true;
    result.score = score;
    result.matches = filterHits + static_cast<int>(query.words.size());  // every word was found
    std::sort(result.found_in.begin(), result.found_in.end());
    return result;
}

std::vector<std::pair<std::size_t, std::size_t>> highlight(const std::string& text, const SearchQuery& query) {
    std::vector<std::pair<std::size_t, std::size_t>> ranges;
    const FoldedText folded = fold_text(text);
    for (const std::u32string& word : query.words) {
        if (auto match = match_word(folded, word)) {
            ranges.insert(ranges.end(), match->ranges.begin(), match->ranges.end());
        }
    }
    std::sort(ranges.begin(), ranges.end());
    std::vector<std::pair<std::size_t, std::size_t>> merged;  // overlapping marks become one
    for (const auto& range : ranges) {
        if (!merged.empty() && range.first <= merged.back().second) {
            merged.back().second = std::max(merged.back().second, range.second);
        } else {
            merged.push_back(range);
        }
    }
    return merged;
}

std::vector<RankedEntry> search_entries(const std::vector<Entry>& entries, const std::vector<Category>& categories,
                                        const SearchQuery& query) {
    std::vector<RankedEntry> ranked;
    for (std::size_t i = 0; i < entries.size(); ++i) {
        std::string categoryName;
        if (entries[i].category_id) {
            for (const Category& category : categories) {
                if (category.id == *entries[i].category_id) {
                    categoryName = category.name;
                }
            }
        }
        SearchResult result = search_entry(entries[i], query, categoryName);
        if (result.matched) {
            ranked.push_back({i, std::move(result)});
        }
    }
    std::stable_sort(ranked.begin(), ranked.end(), [](const RankedEntry& a, const RankedEntry& b) {
        if (a.result.matches != b.result.matches) {
            return a.result.matches > b.result.matches;  // more matches first
        }
        return a.result.score < b.result.score;
    });
    return ranked;
}

}  // namespace vault::core
