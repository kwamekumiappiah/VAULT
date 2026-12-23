// Record format (M14): round trips of every kind, padding, and hostile input.
// All data is synthetic.
#include <algorithm>
#include <cstdint>
#include <limits>
#include <random>
#include <string>
#include <vector>

#include "check.h"
#include "core/init.h"
#include "core/record_format.h"

using namespace vault::core;
using namespace vault::core::record;

namespace {

// --- A small builder for hand-made bodies (to make broken ones on purpose) ---

void put_u32(Bytes& out, std::uint32_t value) {
    for (int i = 0; i < 4; ++i) {
        out.push_back(static_cast<unsigned char>((value >> (8 * i)) & 0xFF));
    }
}

void put_i64(Bytes& out, std::int64_t value) {
    const auto u = static_cast<std::uint64_t>(value);
    for (int i = 0; i < 8; ++i) {
        out.push_back(static_cast<unsigned char>((u >> (8 * i)) & 0xFF));
    }
}

Bytes start(Kind kind, std::uint8_t version = kFormatVersion) {
    return {version, static_cast<unsigned char>(kind)};
}

void field_int(Bytes& out, std::uint8_t tag, std::int64_t value) {
    out.push_back(tag);
    put_u32(out, 8);
    put_i64(out, value);
}

void field_bool(Bytes& out, std::uint8_t tag, unsigned char value) {
    out.push_back(tag);
    put_u32(out, 1);
    out.push_back(value);
}

void field_text(Bytes& out, std::uint8_t tag, const std::string& text) {
    out.push_back(tag);
    put_u32(out, static_cast<std::uint32_t>(text.size()));
    out.insert(out.end(), text.begin(), text.end());
}

Bytes padded(Bytes content) {
    CHECK(pad(content));
    return content;
}

// A hand-made category body: id 7, name, icon, position.
Bytes category_content(const std::string& name = "Work") {
    Bytes b = start(Kind::Category);
    field_int(b, 1, 7);
    field_text(b, 2, name);
    field_text(b, 3, "briefcase");
    field_int(b, 4, 2);
    return b;
}

// The unpadded part of a body.
Bytes content_of(const Bytes& body) {
    const auto size = unpadded_size(body.data(), body.size());
    CHECK(size.has_value());
    return Bytes(body.begin(), body.begin() + static_cast<std::ptrdiff_t>(size.value_or(0)));
}

std::string repeat(const std::string& piece, std::size_t times) {
    std::string out;
    for (std::size_t i = 0; i < times; ++i) {
        out += piece;
    }
    return out;
}

Entry sample_entry() {
    Entry e;
    e.id = 42;
    e.title = "Synthflix";
    e.subtitle = "Streaming service";
    e.username = "demo_user";
    e.has_password = true;                           // but the fact that it has one does
    e.url = "https://synthflix.example";
    e.notes = "Line one\nLine two\twith a tab";
    e.category_id = 3;
    e.favorite = true;
    e.tags = {"streaming", "family"};
    e.created_at = 1700000000;
    e.updated_at = 1700001234;
    e.last_used_at = 1700009999;
    return e;
}

bool same_details(const Entry& a, const Entry& b) {
    return a.id == b.id && a.title == b.title && a.subtitle == b.subtitle && a.username == b.username &&
           a.url == b.url && a.notes == b.notes && a.category_id == b.category_id && a.favorite == b.favorite &&
           a.tags == b.tags && a.created_at == b.created_at && a.updated_at == b.updated_at &&
           a.last_used_at == b.last_used_at && a.has_password == b.has_password &&
           a.password_changed_at == b.password_changed_at;
}

bool same_backups(const std::vector<BackupRecord>& a, const std::vector<BackupRecord>& b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (a[i].at != b[i].at || a[i].path != b[i].path) {
            return false;
        }
    }
    return true;
}

bool same_settings(const Settings& a, const Settings& b) {
    return a.auto_lock_minutes == b.auto_lock_minutes && a.lock_warning_seconds == b.lock_warning_seconds &&
           a.lock_from_unlock == b.lock_from_unlock && a.lock_with_windows == b.lock_with_windows &&
           a.clipboard_seconds == b.clipboard_seconds && a.default_category == b.default_category &&
           a.reveal_hide_seconds == b.reveal_hide_seconds && a.lock_on_minimize == b.lock_on_minimize &&
           a.remember_searches == b.remember_searches && a.recent_generations == b.recent_generations &&
           a.recent_minutes == b.recent_minutes && a.generator_preset == b.generator_preset &&
           a.password_length == b.password_length && a.passphrase_words == b.passphrase_words &&
           a.show_tooltips == b.show_tooltips && a.show_website_icons == b.show_website_icons &&
           a.last_backup_at == b.last_backup_at && same_backups(a.backups, b.backups) &&
           a.keep_password_history == b.keep_password_history;
}

bool same_preset(const GeneratorPreset& a, const GeneratorPreset& b) {
    const GeneratorOptions& o = a.options;
    const GeneratorOptions& p = b.options;
    const PassphraseOptions& w = a.passphrase;
    const PassphraseOptions& x = b.passphrase;
    return a.name == b.name && a.kind == b.kind && a.word_list == b.word_list && o.length == p.length &&
           o.uppercase == p.uppercase && o.lowercase == p.lowercase && o.digits == p.digits &&
           o.symbols == p.symbols && o.exclude_similar == p.exclude_similar &&
           o.avoid_ambiguous == p.avoid_ambiguous && o.min_uppercase == p.min_uppercase &&
           o.min_lowercase == p.min_lowercase && o.min_digits == p.min_digits && o.min_symbols == p.min_symbols &&
           o.custom_symbols == p.custom_symbols && o.exclude_chars == p.exclude_chars &&
           o.start_with_letter == p.start_with_letter && o.no_symbol_at_ends == p.no_symbol_at_ends &&
           o.no_repeated_characters == p.no_repeated_characters &&
           o.no_identical_neighbours == p.no_identical_neighbours && o.no_sequences == p.no_sequences &&
           w.words == x.words && w.min_word_length == x.min_word_length && w.max_word_length == x.max_word_length &&
           w.min_total_length == x.min_total_length && w.max_total_length == x.max_total_length &&
           w.no_repeated_words == x.no_repeated_words && w.unique_first_letters == x.unique_first_letters &&
           w.capitalization == x.capitalization && w.separator == x.separator &&
           w.random_separator == x.random_separator && w.digits == x.digits &&
           w.digit_placement == x.digit_placement && w.symbols == x.symbols &&
           w.symbol_placement == x.symbol_placement && w.symbol_set == x.symbol_set &&
           w.pad_to_length == x.pad_to_length && a.pin.digits == b.pin.digits &&
           a.pin.no_repeats_in_a_row == b.pin.no_repeats_in_a_row && a.pin.no_patterns == b.pin.no_patterns;
}

// True if no decoder accepts `body` as anything.
bool nothing_accepts(const Bytes& body) {
    SecretBytes secret(body.size());
    for (std::size_t i = 0; i < body.size(); ++i) {
        secret.data()[i] = body[i];
    }
    std::string password;
    return !decode_credential(body) && !decode_password(secret, password) && password.empty() &&
           !decode_category(body) && !decode_settings(body) && !decode_generator_preset(body) &&
           !decode_site_icon(body) && !decode_site_banner(body);
}

// Every cut of a valid body's content (re-padded so the padding itself is fine) and every cut
// of the padded body itself must be refused.
bool every_truncation_refused(const Bytes& body) {
    const Bytes content = content_of(body);
    bool all = true;
    for (std::size_t cut = 0; cut < content.size(); ++cut) {
        Bytes part(content.begin(), content.begin() + static_cast<std::ptrdiff_t>(cut));
        if (!pad(part) || !nothing_accepts(part)) {
            all = false;
        }
    }
    for (std::size_t cut = 0; cut < body.size(); ++cut) {
        if (!nothing_accepts(Bytes(body.begin(), body.begin() + static_cast<std::ptrdiff_t>(cut)))) {
            all = false;
        }
    }
    return all;
}

// A fixed seed, so a failure can be reproduced exactly.
std::mt19937 rng(20261218);

// A random number in [0, n).
std::uint32_t uniform(std::uint32_t n) { return std::uniform_int_distribution<std::uint32_t>(0, n - 1)(rng); }

void fill_random(unsigned char* data, std::size_t size) {
    for (std::size_t i = 0; i < size; ++i) {
        data[i] = static_cast<unsigned char>(uniform(256));
    }
}

Bytes secret_to_bytes(const SecretBytes& secret) { return Bytes(secret.data(), secret.data() + secret.size()); }

}  // namespace

int main() {
    CHECK(initialize());

    // --- UTF-8 checking ---
    {
        CHECK(is_valid_utf8(""));
        CHECK(is_valid_utf8("plain ASCII"));
        CHECK(is_valid_utf8("Caf\xC3\xA9 \xE2\x82\xAC \xE6\x97\xA5 \xF0\x9F\x94\x90"));  // é € 日 🔐
        CHECK(is_valid_utf8("\xF4\x8F\xBF\xBF"));  // U+10FFFF, the last code point
        CHECK(!is_valid_utf8("\xC0\x80"));          // overlong NUL
        CHECK(!is_valid_utf8("\xC1\xBF"));          // overlong
        CHECK(!is_valid_utf8("\xE0\x80\xAF"));      // overlong 3-byte
        CHECK(!is_valid_utf8("\xF0\x80\x80\xAF"));  // overlong 4-byte
        CHECK(!is_valid_utf8("\xED\xA0\x80"));      // a surrogate
        CHECK(!is_valid_utf8("\xF4\x90\x80\x80"));  // above U+10FFFF
        CHECK(!is_valid_utf8("\xF5\x80\x80\x80"));
        CHECK(!is_valid_utf8("\xE2\x82"));          // cut off
        CHECK(!is_valid_utf8("\x80"));              // a lone continuation byte
        CHECK(!is_valid_utf8("\xC3\x28"));          // bad continuation
        CHECK(!is_valid_utf8("\xFF"));
    }

    // --- Credential details: round trips ---
    {
        const Entry e = sample_entry();
        const auto body = encode_credential(e, 5);
        CHECK(body.has_value());
        CHECK(body->size() % kPaddingBlock == 0);
        CHECK(kind_of(*body) == Kind::Credential);
        const auto back = decode_credential(*body);
        CHECK(back.has_value());
        CHECK(same_details(back->entry, e));
        CHECK(back->position == 5);
        CHECK(back->entry.has_password);       // only whether there is one (M16)

        // has_password false survives too, and is the only difference in the bytes.
        Entry bare = e;
        bare.has_password = false;
        const auto bare_back = decode_credential(encode_credential(bare, 5).value_or(Bytes{}));
        CHECK(bare_back.has_value() && !bare_back->entry.has_password && same_details(bare_back->entry, bare));
        CHECK(encode_credential(bare, 5) != body);

        // has_password is required: a details body without it (tag 14, the last field) is refused.
        {
            Bytes content = content_of(*body);
            CHECK(content.size() >= 6 && content[content.size() - 6] == 14);
            content.resize(content.size() - 6);  // drop tag 14: 1 tag byte + 4 length bytes + 1 value
            CHECK(!decode_credential(padded(content)));
            Bytes two = content_of(*body);
            two.back() = 2;  // a bool must be 0 or 1
            CHECK(!decode_credential(padded(two)));
        }

        // R4: the password-changed date round-trips; left out while 0 (older vaults have none).
        {
            Entry dated = e;
            dated.password_changed_at = 1700005555;
            const auto dated_back = decode_credential(encode_credential(dated, 5).value_or(Bytes{}));
            CHECK(dated_back.has_value() && dated_back->entry.password_changed_at == 1700005555);
            CHECK(back->entry.password_changed_at == 0);  // `e` has none: decoded as "not known"
        }

        // The password's bytes appear nowhere in the details body.
        const std::string body_text(body->begin(), body->end());
        CHECK(body_text.find("Velvet-Orbit") == std::string::npos);

        // Empty strings, no category, no tags, extreme numbers.
        Entry empty;
        empty.id = std::numeric_limits<std::int64_t>::min();
        empty.created_at = std::numeric_limits<std::int64_t>::max();
        empty.updated_at = -1;
        const auto empty_body = encode_credential(empty, 0);
        CHECK(empty_body.has_value());
        CHECK(empty_body->size() == kPaddingBlock);
        const auto empty_back = decode_credential(*empty_body);
        CHECK(empty_back.has_value());
        CHECK(same_details(empty_back->entry, empty));
        CHECK(!empty_back->entry.category_id.has_value());
        CHECK(empty_back->entry.tags.empty());

        // Category 0 is a real value, kept apart from "no category".
        Entry zero = sample_entry();
        zero.category_id = 0;
        const auto zero_back = decode_credential(encode_credential(zero, 1).value_or(Bytes{}));
        CHECK(zero_back.has_value() && zero_back->entry.category_id == std::optional<std::int64_t>(0));

        // Unicode everywhere.
        Entry uni = sample_entry();
        uni.title = "Caf\xC3\xA9 \xE6\x97\xA5\xE6\x9C\xAC \xF0\x9F\x94\x90";
        uni.username = "d\xC3\xA9mo_\xE2\x82\xAC";
        uni.notes = "\xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82 \xF0\x9F\x98\x80";
        uni.tags = {"\xC3\xA9t\xC3\xA9", "\xF0\x9F\x8E\xAE"};
        const auto uni_back = decode_credential(encode_credential(uni, 9).value_or(Bytes{}));
        CHECK(uni_back.has_value() && same_details(uni_back->entry, uni));

        // Everything at its largest (4-byte characters at the character limit, 10 tags).
        const std::string lock = "\xF0\x9F\x94\x90";  // 4 bytes
        Entry big = sample_entry();
        big.title = repeat(lock, kMaxTitleLength);
        big.subtitle = repeat(lock, kMaxSubtitleLength);
        big.username = repeat(lock, kMaxUsernameLength);
        big.url = repeat(lock, kMaxWebsiteLength);
        big.notes = repeat(lock, kMaxNotesLength);
        big.tags.assign(kMaxTags, repeat(lock, kMaxTagLength));
        const auto big_body = encode_credential(big, 1000000);
        CHECK(big_body.has_value());
        CHECK(big_body.has_value() && big_body->size() <= kMaxBodySize);
        const auto big_back = decode_credential(big_body.value_or(Bytes{}));
        CHECK(big_back.has_value() && same_details(big_back->entry, big));

        // One byte over a cap, too many tags, a negative position, bad UTF-8, a zero character:
        // refused rather than written.
        Entry over = sample_entry();
        over.title = std::string(kMaxTitleBytes + 1, 'a');
        CHECK(!encode_credential(over, 0));
        over = sample_entry();
        over.notes = std::string(kMaxNotesBytes + 1, 'n');
        CHECK(!encode_credential(over, 0));
        over = sample_entry();
        over.tags.assign(kMaxTags + 1, "tag");
        CHECK(!encode_credential(over, 0));
        over = sample_entry();
        over.tags = {std::string(kMaxTagBytes + 1, 't')};
        CHECK(!encode_credential(over, 0));
        CHECK(!encode_credential(sample_entry(), -1));
        over = sample_entry();
        over.username = "demo\xC3";
        CHECK(!encode_credential(over, 0));
        over = sample_entry();
        over.notes = std::string("before\0after", 12);
        CHECK(!encode_credential(over, 0));

        // The same entry always gives the same bytes (one value, one encoding).
        CHECK(encode_credential(e, 5) == body);
    }

    // --- Password bodies ---
    {
        const auto body = encode_password("Velvet-Orbit-Lantern-Quill-47");
        CHECK(body.has_value());
        CHECK(body->size() == kPaddingBlock);
        CHECK(kind_of(secret_to_bytes(*body)) == Kind::Password);
        std::string out = "old contents to be replaced";
        CHECK(decode_password(*body, out));
        CHECK(out == "Velvet-Orbit-Lantern-Quill-47");
        wipe_secret(out);

        const auto empty = encode_password("");
        CHECK(empty.has_value());
        CHECK(decode_password(*empty, out) && out.empty());

        const std::string uni = "p\xC3\xA4ss \xF0\x9F\x94\x90 w\xC3\xB6rd";
        CHECK(decode_password(encode_password(uni).value(), out) && out == uni);

        const std::string longest(kMaxPasswordBytes, 'x');
        const auto big = encode_password(longest);
        CHECK(big.has_value());
        CHECK(big.has_value() && decode_password(*big, out) && out == longest);
        CHECK(!encode_password(std::string(kMaxPasswordBytes + 1, 'x')));
        CHECK(!encode_password("bad\xFF"));
        CHECK(!encode_password(std::string("nul\0inside", 10)));

        // Any password up to 248 bytes gives the same 256-byte body: the size says nothing.
        bool all_one_block = true;
        for (std::size_t n = 0; n <= kPaddingBlock - 8; ++n) {
            const auto b = encode_password(std::string(n, 'p'));
            if (!b || b->size() != kPaddingBlock) {
                all_one_block = false;
            }
        }
        CHECK(all_one_block);

        // A password body isn't a credential, and a credential body isn't a password.
        CHECK(!decode_credential(secret_to_bytes(*body)));
        const Bytes details = encode_credential(sample_entry(), 0).value();
        SecretBytes wrong(details.size());
        for (std::size_t i = 0; i < details.size(); ++i) {
            wrong.data()[i] = details[i];
        }
        out = "stale";
        CHECK(!decode_password(wrong, out));
        CHECK(out.empty());  // on failure the output is emptied, not left with old contents

        // The SecretBytes form (M16): the same bytes, never through a std::string.
        SecretBytes secret_out(3);
        CHECK(decode_password(*body, secret_out));
        const std::string expected = "Velvet-Orbit-Lantern-Quill-47";
        CHECK(secret_out.size() == expected.size() &&
              std::equal(expected.begin(), expected.end(), secret_out.data()));
        CHECK(decode_password(encode_password(uni).value(), secret_out) && secret_out.size() == uni.size());
        CHECK(decode_password(*empty, secret_out) && secret_out.empty());
        secret_out = SecretBytes(4);
        CHECK(!decode_password(wrong, secret_out));
        CHECK(secret_out.empty());
    }

    // --- Categories ---
    {
        Category c;
        c.id = 3;
        c.name = "Finance \xF0\x9F\x92\xB0";
        c.icon = "landmark";
        const auto body = encode_category(c, 4);
        CHECK(body.has_value());
        CHECK(kind_of(body.value_or(Bytes{})) == Kind::Category);
        const auto back = decode_category(body.value_or(Bytes{}));
        CHECK(back.has_value());
        CHECK(back->category.id == 3 && back->category.name == c.name && back->category.icon == "landmark");
        CHECK(back->position == 4);

        Category longest;
        longest.name = repeat("\xF0\x9F\x92\xB0", kMaxCategoryNameLength);
        longest.icon = std::string(kMaxIconNameBytes, 'i');
        CHECK(decode_category(encode_category(longest, 0).value_or(Bytes{})).has_value());
        longest.name += "x";
        CHECK(!encode_category(longest, 0));
        Category empty;
        empty.name = "";
        empty.icon = "";
        CHECK(decode_category(encode_category(empty, 0).value_or(Bytes{})).has_value());
        CHECK(!encode_category(c, -3));
    }

    // --- Settings ---
    {
        const Settings defaults;
        const auto body = encode_settings(defaults);
        CHECK(body.has_value());
        CHECK(body.has_value() && body->size() == kPaddingBlock);
        CHECK(kind_of(body.value_or(Bytes{})) == Kind::Settings);
        const auto back = decode_settings(body.value_or(Bytes{}));
        CHECK(back.has_value() && same_settings(*back, defaults));

        Settings custom;
        custom.auto_lock_minutes = 0;
        custom.lock_warning_seconds = 0;
        custom.lock_from_unlock = false;
        custom.lock_with_windows = false;
        custom.clipboard_seconds = 90;
        custom.default_category = 12;
        custom.reveal_hide_seconds = 0;
        custom.lock_on_minimize = true;
        custom.remember_searches = false;
        custom.recent_generations = false;
        custom.recent_minutes = 15;
        custom.generator_preset = "My bank \xE2\x82\xAC";
        custom.password_length = 64;
        custom.passphrase_words = 3;
        custom.show_tooltips = false;
        custom.show_website_icons = false;
        custom.last_backup_at = 1'800'000'000;
        custom.backups = {BackupRecord{1'800'000'000, "D:\\Backups\\VAULT backup \xE2\x82\xAC.vault"},
                          BackupRecord{1'700'000'000, "C:\\Users\\Demo\\Documents\\old.vault"}};
        const auto custom_back = decode_settings(encode_settings(custom).value_or(Bytes{}));
        CHECK(custom_back.has_value() && same_settings(*custom_back, custom));

        // What is stored is sanitized: an out-of-range value comes back in range.
        Settings odd;
        odd.auto_lock_minutes = 7;
        odd.password_length = 500;
        const auto odd_back = decode_settings(encode_settings(odd).value_or(Bytes{}));
        CHECK(odd_back.has_value() && same_settings(*odd_back, sanitized(odd)));

        // Backups are sanitized too: newest first, each path once, no empty or timeless entries,
        // at most kMaxBackupHistory.
        Settings many;
        many.backups = {BackupRecord{5, "a.vault"}, BackupRecord{9, "b.vault"}, BackupRecord{7, "a.vault"},
                        BackupRecord{0, "never.vault"}, BackupRecord{8, ""}};
        const Settings tidy = sanitized(many);
        CHECK(same_backups(tidy.backups, {BackupRecord{9, "b.vault"}, BackupRecord{7, "a.vault"}}));
        for (int i = 1; i <= 30; ++i) {
            many.backups.push_back(BackupRecord{100 + i, "many-" + std::to_string(i) + ".vault"});
        }
        const auto many_back = decode_settings(encode_settings(many).value_or(Bytes{}));
        CHECK(many_back.has_value() && many_back->backups.size() == kMaxBackupHistory);
        CHECK(many_back.has_value() && many_back->backups.front().at == 130);

        // A hand-made settings body with a value inside the format's range but outside the app's
        // (9 minutes) is accepted and sanitized on reading.
        Bytes b = start(Kind::Settings);
        field_int(b, 1, 9);
        field_int(b, 2, 15);
        field_bool(b, 3, 1);
        field_bool(b, 4, 1);
        field_int(b, 5, 20);
        field_int(b, 7, 30);
        field_bool(b, 8, 0);
        field_bool(b, 9, 1);
        field_bool(b, 10, 1);
        field_int(b, 11, 5);
        field_text(b, 12, "Strong");
        field_int(b, 13, 20);
        field_int(b, 14, 5);
        const auto handmade = decode_settings(padded(b));
        CHECK(handmade.has_value() && handmade->auto_lock_minutes == 10);  // 9 -> nearest choice
        CHECK(handmade.has_value() && !handmade->default_category.has_value());
        // Saved before R5, so it has no tooltips field (tag 15): tooltips stay on.
        CHECK(handmade.has_value() && handmade->show_tooltips);
        Bytes with_tooltips_off = b;
        field_bool(with_tooltips_off, 15, 0);
        const auto quiet = decode_settings(padded(with_tooltips_off));
        CHECK(quiet.has_value() && !quiet->show_tooltips);
        // Saved before W2, so it has no website icons field (tag 16): icons are on.
        CHECK(handmade.has_value() && handmade->show_website_icons);
        Bytes with_icons_off = with_tooltips_off;
        field_bool(with_icons_off, 16, 0);
        const auto icons_off = decode_settings(padded(with_icons_off));
        CHECK(icons_off.has_value() && !icons_off->show_website_icons);

        // Numbers outside [0, kMaxSmallNumber] are refused (they could overflow sums later).
        Bytes neg = b;
        neg[2 + 5] = 0xFF;  // first value byte of tag 1
        for (int i = 1; i < 8; ++i) {
            neg[2 + 5 + i] = 0xFF;  // -1
        }
        CHECK(!decode_settings(padded(neg)));
        Bytes huge = start(Kind::Settings);
        field_int(huge, 1, kMaxSmallNumber + 1);
        huge.insert(huge.end(), b.begin() + 2 + 13, b.end());  // the rest of the fields, unchanged
        CHECK(!decode_settings(padded(huge)));
        Bytes at_max = start(Kind::Settings);
        field_int(at_max, 1, kMaxSmallNumber);
        at_max.insert(at_max.end(), b.begin() + 2 + 13, b.end());
        CHECK(decode_settings(padded(at_max)).has_value());
    }

    // --- Generator presets ---
    {
        GeneratorPreset preset;
        preset.name = "Bank rules \xE2\x9C\x93";
        preset.kind = GeneratorPreset::Kind::Words;
        preset.word_list = 1;
        preset.options.length = 32;
        preset.options.symbols = false;
        preset.options.exclude_similar = true;
        preset.options.avoid_ambiguous = true;
        preset.options.min_uppercase = 2;
        preset.options.min_lowercase = 3;
        preset.options.min_digits = 4;
        preset.options.min_symbols = 1;
        preset.options.custom_symbols = "!@#";
        preset.options.exclude_chars = "0O";
        preset.options.start_with_letter = true;
        preset.options.no_symbol_at_ends = true;
        preset.options.no_repeated_characters = true;
        preset.options.no_identical_neighbours = true;
        preset.options.no_sequences = true;
        preset.passphrase.words = 7;
        preset.passphrase.min_word_length = 4;
        preset.passphrase.max_word_length = 8;
        preset.passphrase.min_total_length = 20;
        preset.passphrase.max_total_length = 90;
        preset.passphrase.no_repeated_words = true;
        preset.passphrase.unique_first_letters = true;
        preset.passphrase.capitalization = Capitalization::RandomLetters;
        preset.passphrase.separator = "\xE2\x80\xA2";  // •
        preset.passphrase.random_separator = true;
        preset.passphrase.digits = 3;
        preset.passphrase.digit_placement = Placement::Spread;
        preset.passphrase.symbols = 2;
        preset.passphrase.symbol_placement = Placement::Between;
        preset.passphrase.symbol_set = "$%";
        preset.passphrase.pad_to_length = 40;
        preset.pin.digits = 8;
        preset.pin.no_repeats_in_a_row = true;
        preset.pin.no_patterns = true;
        const auto body = encode_generator_preset(preset);
        CHECK(body.has_value());
        CHECK(kind_of(body.value_or(Bytes{})) == Kind::GeneratorPreset);
        const auto back = decode_generator_preset(body.value_or(Bytes{}));
        CHECK(back.has_value() && same_preset(*back, preset));

        for (const auto kind : {GeneratorPreset::Kind::Characters, GeneratorPreset::Kind::Pin}) {
            GeneratorPreset other;
            other.name = "Other";
            other.kind = kind;
            const auto other_back = decode_generator_preset(encode_generator_preset(other).value_or(Bytes{}));
            CHECK(other_back.has_value() && same_preset(*other_back, other));
        }

        GeneratorPreset bad = preset;
        bad.options.length = -1;
        CHECK(!encode_generator_preset(bad));
        bad = preset;
        bad.word_list = 2;
        CHECK(!encode_generator_preset(bad));
        bad = preset;
        bad.passphrase.capitalization = static_cast<Capitalization>(6);
        CHECK(!encode_generator_preset(bad));
        bad = preset;
        bad.name = std::string(kMaxPresetNameBytes + 1, 'n');
        CHECK(!encode_generator_preset(bad));

        // An enum value that names no choice is refused when reading, too: change the stored
        // capitalization (tag 47) to 6.
        Bytes content = content_of(body.value_or(Bytes{}));
        bool changed = false;
        for (std::size_t at = 2; at + 5 <= content.size();) {
            const std::uint32_t length = content[at + 1] | (content[at + 2] << 8) | (content[at + 3] << 16) |
                                         (static_cast<std::uint32_t>(content[at + 4]) << 24);
            if (content[at] == 47) {
                content[at + 5] = 6;
                changed = true;
            }
            at += 5 + length;
        }
        CHECK(changed);
        CHECK(!decode_generator_preset(padded(content)));
    }

    // --- Padding ---
    {
        // Titles of different lengths within one step give bodies of the same size.
        Entry a = sample_entry();
        Entry b = sample_entry();
        a.title = "A";
        b.title = std::string(30, 'B');  // the sample's other fields take ~220 bytes: both fit one block
        CHECK(encode_credential(a, 0)->size() == kPaddingBlock);
        CHECK(encode_credential(a, 0)->size() == encode_credential(b, 0)->size());
        // Usernames of 60 and 200 characters (same title): both two blocks.
        a.title = b.title;
        a.username = std::string(60, 'u');
        b.username = std::string(200, 'u');
        CHECK(encode_credential(a, 0)->size() == encode_credential(b, 0)->size());

        // pad / unpadded_size round trip for every length up to three blocks.
        bool round_trips = true;
        for (std::size_t n = 0; n <= 3 * kPaddingBlock; ++n) {
            Bytes bytes(n, 0x80);  // content bytes that look like padding, to be tricky
            if (!pad(bytes) || bytes.size() % kPaddingBlock != 0 || bytes.size() <= n ||
                bytes.size() > n + kPaddingBlock || unpadded_size(bytes.data(), bytes.size()) != n) {
                round_trips = false;
            }
        }
        CHECK(round_trips);

        // Too big to pad: refused and left unchanged.
        Bytes too_big(kMaxBodySize, 1);
        CHECK(!pad(too_big));
        CHECK(too_big.size() == kMaxBodySize);
        Bytes largest(kMaxBodySize - 1, 1);
        CHECK(pad(largest) && largest.size() == kMaxBodySize);

        // Malformed padding.
        Bytes no_marker(kPaddingBlock, 0);
        CHECK(!unpadded_size(no_marker.data(), no_marker.size()));
        Bytes junk_after(kPaddingBlock, 0);
        junk_after[100] = 0x80;
        junk_after[200] = 0x01;
        CHECK(!unpadded_size(junk_after.data(), junk_after.size()));
        Bytes odd_size(kPaddingBlock + 1, 0);
        odd_size.back() = 0x80;
        CHECK(!unpadded_size(odd_size.data(), odd_size.size()));
        CHECK(!unpadded_size(nullptr, 0));
        Bytes over(kMaxBodySize + kPaddingBlock, 0);
        over[0] = 0x80;
        CHECK(!unpadded_size(over.data(), over.size()));
    }

    // --- Hostile input ---
    {
        GeneratorPreset preset;
        preset.name = "Truncate me";
        Category category;
        category.name = "Work";
        const std::vector<Bytes> valid = {
            encode_credential(sample_entry(), 3).value_or(Bytes{}),
            secret_to_bytes(encode_password("Velvet-Orbit-Lantern-Quill-47").value()),
            encode_category(category, 1).value_or(Bytes{}),
            encode_settings(Settings{}).value_or(Bytes{}),
            encode_generator_preset(preset).value_or(Bytes{}),
        };
        for (const Bytes& body : valid) {
            CHECK(!body.empty());
            CHECK(every_truncation_refused(body));

            // A wrong version byte or an unknown kind byte.
            for (const unsigned char version : {0, 2, 255}) {
                Bytes changed = body;
                changed[0] = version;
                CHECK(nothing_accepts(changed));
                CHECK(!kind_of(changed));
            }
            for (const unsigned char kind : {0, 10, 255}) {  // 6-9: icon (W2), banner (W3), history, old password (D1)
                Bytes changed = body;
                changed[1] = kind;
                CHECK(nothing_accepts(changed));
                CHECK(!kind_of(changed));
            }

            // The first field's length made too big, too small, or absurd.
            const Bytes content = content_of(body);
            for (const std::uint32_t length : {0u, 7u, 9u, 0xFFFFu, 0x7FFFFFFFu, 0xFFFFFFFFu}) {
                Bytes changed = content;
                changed[3] = static_cast<unsigned char>(length & 0xFF);
                changed[4] = static_cast<unsigned char>((length >> 8) & 0xFF);
                changed[5] = static_cast<unsigned char>((length >> 16) & 0xFF);
                changed[6] = static_cast<unsigned char>((length >> 24) & 0xFF);
                const std::uint32_t original = content[3] | (content[4] << 8) | (content[5] << 16) |
                                               (static_cast<std::uint32_t>(content[6]) << 24);
                if (length != original) {
                    CHECK(nothing_accepts(padded(changed)));
                }
            }

            // Extra bytes after the last field, and an unknown tag at the end.
            Bytes trailing = content;
            trailing.push_back(0x00);
            CHECK(nothing_accepts(padded(trailing)));
            Bytes unknown = content;
            field_int(unknown, 250, 1);
            CHECK(nothing_accepts(padded(unknown)));
        }

        // Hand-made category bodies: the baseline parses, each broken copy doesn't.
        CHECK(decode_category(padded(category_content())).has_value());
        {
            Bytes dup = start(Kind::Category);  // a repeated tag
            field_int(dup, 1, 7);
            field_int(dup, 1, 8);
            field_text(dup, 2, "Work");
            field_text(dup, 3, "briefcase");
            field_int(dup, 4, 2);
            CHECK(!decode_category(padded(dup)));

            Bytes order = start(Kind::Category);  // tags out of order
            field_int(order, 1, 7);
            field_text(order, 3, "briefcase");
            field_text(order, 2, "Work");
            field_int(order, 4, 2);
            CHECK(!decode_category(padded(order)));

            Bytes missing = start(Kind::Category);  // a required field left out
            field_int(missing, 1, 7);
            field_text(missing, 2, "Work");
            field_int(missing, 4, 2);
            CHECK(!decode_category(padded(missing)));

            Bytes wrong_type = start(Kind::Category);  // a number where text belongs
            field_int(wrong_type, 1, 7);
            field_int(wrong_type, 2, 5);
            field_text(wrong_type, 3, "briefcase");
            field_int(wrong_type, 4, 2);
            CHECK(!decode_category(padded(wrong_type)));

            CHECK(!decode_category(padded(category_content("bad\xC0\x80"))));  // overlong UTF-8
            CHECK(!decode_category(padded(category_content(std::string("a\0b", 3)))));
            CHECK(!decode_category(padded(category_content(std::string(kMaxCategoryNameBytes + 1, 'c')))));
            CHECK(decode_category(padded(category_content(std::string(kMaxCategoryNameBytes, 'c')))).has_value());

            Bytes negative = start(Kind::Category);  // a negative position
            field_int(negative, 1, 7);
            field_text(negative, 2, "Work");
            field_text(negative, 3, "briefcase");
            field_int(negative, 4, -1);
            CHECK(!decode_category(padded(negative)));
        }

        // Booleans other than 0 and 1, and lists that lie about their items.
        {
            Settings s;
            Bytes body = content_of(encode_settings(s).value_or(Bytes{}));
            // Tag 3 (lock_from_unlock) is the third field: header 2 + two int fields of 13 bytes.
            const std::size_t at = 2 + 13 + 13;
            CHECK(body[at] == 3);
            body[at + 5] = 2;
            CHECK(!decode_settings(padded(body)));

            Entry e = sample_entry();
            e.tags = {"one"};
            Bytes cred = content_of(encode_credential(e, 0).value_or(Bytes{}));
            // Find the tags field (tag 7) and make its item length claim more than is there.
            bool found = false;
            for (std::size_t i = 2; i + 5 <= cred.size();) {
                const std::uint32_t length = cred[i + 1] | (cred[i + 2] << 8) | (cred[i + 3] << 16) |
                                             (static_cast<std::uint32_t>(cred[i + 4]) << 24);
                if (cred[i] == 7) {
                    Bytes lying = cred;
                    lying[i + 5] = 200;  // item length 200, but only 3 bytes follow
                    CHECK(!decode_credential(padded(lying)));
                    Bytes short_item = cred;
                    short_item[i + 5] = 2;  // item length 2: one byte is left over, too short for a length
                    CHECK(!decode_credential(padded(short_item)));
                    found = true;
                }
                i += 5 + length;
            }
            CHECK(found);

            // Eleven tags written by hand: refused.
            Entry many = sample_entry();
            many.tags.assign(kMaxTags, "t");
            Bytes ten = content_of(encode_credential(many, 0).value_or(Bytes{}));
            for (std::size_t i = 2; i + 5 <= ten.size();) {
                const std::uint32_t length = ten[i + 1] | (ten[i + 2] << 8) | (ten[i + 3] << 16) |
                                             (static_cast<std::uint32_t>(ten[i + 4]) << 24);
                if (ten[i] == 7) {
                    Bytes eleven(ten.begin(), ten.begin() + static_cast<std::ptrdiff_t>(i));
                    eleven.push_back(7);
                    put_u32(eleven, length + 5);
                    eleven.insert(eleven.end(), ten.begin() + static_cast<std::ptrdiff_t>(i + 5),
                                  ten.begin() + static_cast<std::ptrdiff_t>(i + 5 + length));
                    put_u32(eleven, 1);
                    eleven.push_back('t');
                    eleven.insert(eleven.end(), ten.begin() + static_cast<std::ptrdiff_t>(i + 5 + length), ten.end());
                    CHECK(!decode_credential(padded(eleven)));
                    break;
                }
                i += 5 + length;
            }
        }

        // Bodies that are too big, empty, or only a header.
        CHECK(nothing_accepts(Bytes{}));
        CHECK(nothing_accepts(padded(Bytes{})));
        CHECK(nothing_accepts(padded(start(Kind::Credential))));
        CHECK(nothing_accepts(padded(Bytes{kFormatVersion})));
        Bytes oversized = category_content();
        oversized.resize(kMaxBodySize + 1, 0);
        CHECK(!pad(oversized));
        Bytes oversized_padded(kMaxBodySize + kPaddingBlock, 0);
        oversized_padded[0] = kFormatVersion;
        oversized_padded[1] = static_cast<unsigned char>(Kind::Category);
        oversized_padded[kMaxBodySize] = 0x80;
        CHECK(nothing_accepts(oversized_padded));

        // Random garbage, in many sizes: never accepted, never a crash.
        bool garbage_refused = true;
        for (int round = 0; round < 3000; ++round) {
            const std::size_t size = (round % 3 == 0) ? uniform(2048)
                                                      : kPaddingBlock * (1 + uniform(4));
            Bytes noise(size);
            if (size > 0) {
                fill_random(noise.data(), noise.size());
            }
            if (!nothing_accepts(noise)) {
                garbage_refused = false;
            }
        }
        CHECK(garbage_refused);

        // Garbage behind a correct header and padding, and valid bodies with random bytes
        // changed: these reach deep into the parser. Whatever it decides, it must not crash or
        // read out of bounds (run under a sanitizer to see the latter).
        for (int round = 0; round < 3000; ++round) {
            Bytes noise = start(static_cast<Kind>(1 + uniform(5)));
            const std::size_t extra = uniform(600);
            const std::size_t before = noise.size();
            noise.resize(before + extra);
            if (extra > 0) {
                fill_random(noise.data() + before, extra);
            }
            static_cast<void>(nothing_accepts(padded(noise)));

            Bytes mutated = content_of(valid[uniform(static_cast<std::uint32_t>(valid.size()))]);
            for (int flips = 0; flips < 3; ++flips) {
                const std::size_t at = 2 + uniform(static_cast<std::uint32_t>(mutated.size() - 2));
                mutated[at] = static_cast<unsigned char>(uniform(256));
            }
            static_cast<void>(nothing_accepts(padded(mutated)));
        }
    }

    // --- Site icons (W2) ---
    {
        const Bytes png = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A, 1, 2, 3, 4};
        site_icon::SiteIcon icon;
        icon.host = "example.com";
        icon.checked_at = 1'800'000'000;
        icon.png = png;
        const std::optional<Bytes> body = encode_site_icon(icon);
        CHECK(body.has_value() && kind_of(*body) == Kind::SiteIcon);
        const auto back = decode_site_icon(body.value_or(Bytes{}));
        CHECK(back.has_value() && back->host == icon.host && back->checked_at == icon.checked_at && back->png == png);
        CHECK(body.has_value() && every_truncation_refused(*body));
        // Nothing else reads it as its own kind, and it reads nothing else.
        CHECK(body.has_value() && !decode_settings(*body) && !decode_credential(*body));

        // "This site has no icon": an empty image.
        site_icon::SiteIcon none = icon;
        none.png.clear();
        const auto none_back = decode_site_icon(encode_site_icon(none).value_or(Bytes{}));
        CHECK(none_back.has_value() && none_back->png.empty());

        // Only what VAULT itself would write.
        site_icon::SiteIcon bad = icon;
        bad.host = "www.example.com";  // not in icon_host()'s form
        CHECK(!encode_site_icon(bad));
        bad.host = "192.168.1.1";
        CHECK(!encode_site_icon(bad));
        bad = icon;
        bad.png = {'G', 'I', 'F', '8', '9', 'a'};  // VAULT only keeps the PNGs it makes
        CHECK(!encode_site_icon(bad));
        bad.png = png;
        bad.png.resize(site_icon::kMaxStoredBytes + 1);
        CHECK(!encode_site_icon(bad));
        bad = icon;
        bad.checked_at = -1;
        CHECK(!encode_site_icon(bad));

        // A hand-made body that breaks the same rules is refused when read.
        const auto hand_made = [](const std::string& host, const std::string& image) {
            Bytes hand = start(Kind::SiteIcon);
            field_text(hand, 1, host);
            field_int(hand, 2, 5);
            field_text(hand, 3, image);  // raw bytes, written the same way as text
            return decode_site_icon(padded(hand));
        };
        CHECK(hand_made("example.com", "").has_value());
        CHECK(!hand_made("localhost", "").has_value());
        CHECK(!hand_made("Example.com", "").has_value());
        CHECK(!hand_made("example.com", "GIF89a").has_value());
        CHECK(hand_made("example.com", std::string("\x89PNG\r\n\x1A\n", 8)).has_value());
    }

    // --- Site banners (W3) ---
    {
        const Bytes jpeg = {0xFF, 0xD8, 0xFF, 0xE0, 1, 2, 3, 4};
        site_icon::SiteBanner banner;
        banner.host = "example.com";
        banner.checked_at = 1'800'000'000;
        banner.jpeg = jpeg;
        const std::optional<Bytes> body = encode_site_banner(banner);
        CHECK(body.has_value() && kind_of(*body) == Kind::SiteBanner);
        const auto back = decode_site_banner(body.value_or(Bytes{}));
        CHECK(back.has_value() && back->host == banner.host && back->checked_at == banner.checked_at &&
              back->jpeg == jpeg);
        CHECK(body.has_value() && every_truncation_refused(*body));
        CHECK(body.has_value() && !decode_site_icon(*body));  // a banner is never read as an icon

        site_icon::SiteBanner none = banner;
        none.jpeg.clear();
        CHECK(decode_site_banner(encode_site_banner(none).value_or(Bytes{})).has_value());

        site_icon::SiteBanner bad = banner;
        bad.jpeg = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};  // VAULT only keeps the JPEGs it makes
        CHECK(!encode_site_banner(bad));
        bad.jpeg = jpeg;
        bad.jpeg.resize(site_icon::kMaxStoredBannerBytes + 1);
        CHECK(!encode_site_banner(bad));
        bad = banner;
        bad.host = "localhost";
        CHECK(!encode_site_banner(bad));
    }

    // --- A credential's activity and previous passwords (D1) ---
    {
        HistoryRecord log;
        log.credential_id = 42;
        log.events = {history::Event{1'800'000'200, history::EventKind::CopiedPassword, 0},
                      history::Event{1'800'000'100, history::EventKind::Edited, history::kTitle | history::kTags}};
        const std::optional<Bytes> body = encode_history(log);
        CHECK(body.has_value() && kind_of(*body) == Kind::History);
        const auto back = decode_history(body.value_or(Bytes{}));
        CHECK(back.has_value() && back->credential_id == 42 && back->events == log.events);
        CHECK(body.has_value() && every_truncation_refused(*body));
        CHECK(decode_history(encode_history(HistoryRecord{42, {}}).value_or(Bytes{})).has_value());  // empty is fine

        HistoryRecord bad = log;
        bad.credential_id = 0;
        CHECK(!encode_history(bad));
        bad = log;
        bad.events[0].at = -1;
        CHECK(!encode_history(bad));
        bad = log;
        bad.events[1].fields = 1u << 20;  // not a field VAULT has
        CHECK(!encode_history(bad));
        bad = log;
        bad.events.assign(history::kMaxEvents + 1, log.events[0]);
        CHECK(!encode_history(bad));

        const std::optional<Bytes> old = encode_old_password(OldPasswordRecord{42, 1'800'000'300, 3});
        CHECK(old.has_value() && kind_of(*old) == Kind::OldPassword);
        const auto old_back = decode_old_password(old.value_or(Bytes{}));
        CHECK(old_back.has_value() && old_back->credential_id == 42 && old_back->retired_at == 1'800'000'300 &&
              old_back->sequence == 3);
        CHECK(old.has_value() && every_truncation_refused(*old));
        CHECK(old.has_value() && !decode_history(*old) && !decode_credential(*old));  // never read as another kind
        CHECK(!encode_old_password(OldPasswordRecord{42, -5, 0}));
    }

    return vault::test::result();
}
