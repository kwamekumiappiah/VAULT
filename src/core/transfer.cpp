#include "core/transfer.h"
#include "core/translatable.h"

#include <algorithm>
#include <set>

#include "core/categories.h"
#include "core/csv.h"
#include "core/entry_edit.h"
#include "core/password_generator.h"  // wipe_secret
#include "core/record_format.h"       // is_valid_utf8
#include "core/text_rules.h"
#include "core/url.h"

namespace vault::core::transfer {

namespace {

// What each column holds, once the header is read. -1 = the file has no such column.
struct Columns {
    int title = -1;
    int url = -1;
    int username = -1;
    int email = -1;  // Proton Pass: a separate email; used as the username if there is none
    int password = -1;
    int notes = -1;
    int folder = -1;
    int tags = -1;
    int favorite = -1;
    int totp = -1;
    int type = -1;           // Bitwarden / Proton Pass: login, note, card, identity, ...
    int fields = -1;         // Bitwarden: custom fields, kept in the notes
    int created_ms = -1;     // Firefox: milliseconds since 1970
    int changed_ms = -1;     // Firefox: when the password was last changed
    int created_s = -1;      // Proton Pass: seconds since 1970
};

int find(const std::vector<std::string>& header, std::initializer_list<const char*> names) {
    for (const char* name : names) {
        for (std::size_t i = 0; i < header.size(); ++i) {
            if (header[i] == name) {
                return static_cast<int>(i);
            }
        }
    }
    return -1;
}

bool has(const std::vector<std::string>& header, const char* name) { return find(header, {name}) >= 0; }

Source detect(const std::vector<std::string>& h) {
    if (h == std::vector<std::string>{"name", "url", "username", "password", "note", "folder", "tags", "favorite"}) {
        return Source::Vault;
    }
    if (has(h, "login_password") && has(h, "login_uri")) {
        return Source::Bitwarden;
    }
    if (has(h, "grouping") && has(h, "extra")) {
        return Source::LastPass;
    }
    if (has(h, "httprealm") || has(h, "formactionorigin")) {
        return Source::Firefox;
    }
    if (has(h, "vault") && (has(h, "createtime") || has(h, "email"))) {
        return Source::ProtonPass;
    }
    if (has(h, "otpauth") || (has(h, "title") && has(h, "archived"))) {
        return Source::OnePassword;
    }
    if (has(h, "group") && has(h, "title")) {
        return Source::KeePassXC;
    }
    if (has(h, "account") && has(h, "login name")) {
        return Source::KeePass;
    }
    if (h.size() <= 5 && has(h, "name") && has(h, "url") && has(h, "username") && has(h, "password")) {
        return Source::Chrome;
    }
    return Source::Generic;
}

Columns map_columns(const std::vector<std::string>& h) {
    Columns c;
    c.title = find(h, {"name", "title", "account", "item name", "item"});
    c.url = find(h, {"login_uri", "url", "website", "web site", "uri", "login url", "address"});
    c.username = find(h, {"login_username", "username", "user name", "login name", "login", "user"});
    c.email = find(h, {"email", "e-mail"});
    if (c.username < 0) {
        c.username = c.email;  // the email is the username
        c.email = -1;
    }
    c.password = find(h, {"login_password", "password", "pass"});
    c.notes = find(h, {"notes", "note", "comments", "comment", "extra"});
    c.folder = find(h, {"folder", "group", "grouping", "vault", "category"});
    c.tags = find(h, {"tags", "labels"});
    c.favorite = find(h, {"favorite", "favourite", "fav"});
    c.totp = find(h, {"login_totp", "totp", "otpauth", "otp"});
    c.type = find(h, {"type"});
    c.fields = find(h, {"fields"});
    c.created_ms = find(h, {"timecreated"});
    c.changed_ms = find(h, {"timepasswordchanged"});
    c.created_s = find(h, {"createtime"});
    return c;
}

// The cell `column` of `row` ("" if the file has no such column or the row is short).
const std::string& cell(const csv::Row& row, int column) {
    static const std::string kNone;
    return column >= 0 && static_cast<std::size_t>(column) < row.size() ? row[static_cast<std::size_t>(column)]
                                                                         : kNone;
}

// The first `characters` characters of UTF-8 `text` (never cutting one in half).
std::string first_characters(const std::string& text, std::size_t characters) {
    std::size_t count = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const auto byte = static_cast<unsigned char>(text[i]);
        if ((byte & 0xC0) != 0x80) {  // the first byte of a character
            if (count == characters) {
                return text.substr(0, i);
            }
            ++count;
        }
    }
    return text;
}

bool is_yes(const std::string& value) {
    const std::string v = ascii_lower(trim(value));
    return v == "1" || v == "true" || v == "yes" || v == "x" || v == "y";
}

// A number of seconds since 1970 from text ("" or nonsense: 0). `divide`: 1000 for milliseconds.
std::int64_t read_time(const std::string& value, std::int64_t divide, std::int64_t now) {
    const std::string v = trim(value);
    if (v.empty() || v.size() > 19) {
        return 0;
    }
    std::int64_t number = 0;
    for (const char ch : v) {
        if (ch < '0' || ch > '9') {
            return 0;
        }
        number = number * 10 + (ch - '0');
    }
    number /= divide;
    return number > 0 && number <= now ? number : 0;  // a date in the future is a mistake
}

// The folder's last part ("Root/Work/Banking" -> "Banking"), cleaned and at most
// kMaxCategoryNameLength characters.
std::string folder_name(const std::string& value) {
    std::string name = trim(value);
    const std::size_t cut = name.find_last_of("/\\");
    if (cut != std::string::npos) {
        name = trim(name.substr(cut + 1));
    }
    name = clean_category_name(name);
    if (ascii_lower(name) == "root") {
        return std::string();  // KeePass's top group isn't a folder anyone made
    }
    return first_characters(name, kMaxCategoryNameLength);
}

std::vector<std::string> split_tags(const std::string& value) {
    std::vector<std::string> tags;
    std::string current;
    const auto finish = [&] {
        std::string tag = first_characters(trim(current), kMaxTagLength);
        current.clear();
        if (!tag.empty() && tags.size() < kMaxTags &&
            std::none_of(tags.begin(), tags.end(), [&tag](const std::string& t) { return ascii_lower(t) == ascii_lower(tag); })) {
            tags.push_back(tag);
        }
    };
    for (const char ch : value) {
        if (ch == ',' || ch == ';') {
            finish();
        } else {
            current.push_back(ch);
        }
    }
    finish();
    return tags;
}

void add_line(std::string& notes, const std::string& line) {
    if (line.empty()) {
        return;
    }
    if (!notes.empty()) {
        notes += '\n';
    }
    notes += line;
}

std::string duplicate_key(const Entry& e) {
    const std::string domain = ascii_lower(display_domain(e.url));
    if (!domain.empty()) {
        return "w\n" + domain + '\n' + ascii_lower(trim(e.username));
    }
    return "t\n" + ascii_lower(trim(e.title)) + '\n' + ascii_lower(trim(e.username));
}

}  // namespace

const char* source_name(Source source) {
    switch (source) {
        case Source::Vault: return "VAULT";
        case Source::Chrome: return "Chrome, Edge or Brave";
        case Source::Firefox: return "Firefox";
        case Source::Bitwarden: return "Bitwarden";
        case Source::OnePassword: return "1Password";
        case Source::LastPass: return "LastPass";
        case Source::KeePassXC: return "KeePassXC";
        case Source::KeePass: return "KeePass";
        case Source::ProtonPass: return "Proton Pass";
        case Source::Generic: return "CSV";
    }
    return "CSV";
}

ReadError read_import(std::string_view file, std::int64_t now, ImportFile& out) {
    wipe_items(out.items);
    out = ImportFile{};
    if (file.size() > kMaxImportBytes) {
        return ReadError::TooLarge;
    }
    if (file.find('\0') != std::string_view::npos || !record::is_valid_utf8(file)) {
        return ReadError::NotText;
    }
    std::vector<csv::Row> rows;
    const csv::ParseResult parsed = csv::parse(file, rows, kMaxImportRows + 1);
    if (parsed.error != csv::ParseError::None) {
        csv::wipe_rows(rows);
        out.line = parsed.line;
        return parsed.error == csv::ParseError::TooManyRows ? ReadError::TooManyRows : ReadError::BadCsv;
    }
    if (rows.empty()) {
        return ReadError::NoColumns;
    }
    std::vector<std::string> header;
    for (const std::string& name : rows.front()) {
        header.push_back(ascii_lower(trim(name)));
    }
    out.source = detect(header);
    const Columns c = map_columns(header);
    if (c.password < 0 || (c.title < 0 && c.url < 0)) {
        csv::wipe_rows(rows);
        return ReadError::NoColumns;
    }
    if (rows.size() == 1) {
        csv::wipe_rows(rows);
        return ReadError::Empty;
    }

    out.items.reserve(rows.size() - 1);
    for (std::size_t r = 1; r < rows.size(); ++r) {
        const csv::Row& row = rows[r];
        const std::size_t line = r + 1;  // a good guess: off only after a field with a line break in it
        const std::string type = ascii_lower(trim(cell(row, c.type)));
        if (!type.empty() && type != "login" && type != "note" && type != "1" && type != "2") {
            ++out.not_logins;  // a card, an identity, an alias, ...
            continue;
        }

        ImportedItem item;
        item.line = line;
        Entry& e = item.details;
        e.url = trim(cell(row, c.url));
        std::string more_websites;
        if (out.source == Source::Bitwarden) {
            // Bitwarden puts every website of a login in one cell, separated by commas.
            const std::size_t comma = e.url.find(',');
            if (comma != std::string::npos) {
                more_websites = trim(e.url.substr(comma + 1));
                e.url = trim(e.url.substr(0, comma));
            }
        }
        if (out.source == Source::LastPass && e.url == "http://sn") {
            e.url.clear();  // LastPass's mark for a secure note
        }
        e.username = trim(cell(row, c.username));
        const std::string email = trim(cell(row, c.email));
        if (e.username.empty()) {
            e.username = email;  // Proton Pass: the email is the sign-in when no username is given
        }
        e.title = trim(cell(row, c.title));
        if (e.title.empty()) {
            e.title = !display_domain(e.url).empty() ? display_domain(e.url)
                      : !e.username.empty()          ? e.username
                                                     : std::string("Imported item");
        }
        e.title = first_characters(e.title, kMaxTitleLength);
        e.notes = cell(row, c.notes);
        if (!email.empty() && email != e.username) {
            add_line(e.notes, "Email: " + email);
        }
        add_line(e.notes, more_websites.empty() ? std::string() : "Other websites: " + more_websites);
        if (const std::string totp = trim(cell(row, c.totp)); !totp.empty()) {
            add_line(e.notes, "One-time code key (TOTP): " + totp);
        }
        if (const std::string fields = trim(cell(row, c.fields)); !fields.empty()) {
            add_line(e.notes, "Fields: " + fields);
        }
        e.tags = split_tags(cell(row, c.tags));
        e.favorite = is_yes(cell(row, c.favorite));
        item.folder = folder_name(cell(row, c.folder));

        std::int64_t created = read_time(cell(row, c.created_ms), 1000, now);
        if (created == 0) {
            created = read_time(cell(row, c.created_s), 1, now);
        }
        const std::int64_t changed = read_time(cell(row, c.changed_ms), 1000, now);
        e.created_at = created != 0 ? created : now;
        e.updated_at = now;
        e.last_used_at = 0;
        e.password_changed_at = changed != 0 ? changed : e.created_at;

        // What VAULT can't store: the row is listed as a problem instead (never with its value).
        const std::string& password = cell(row, c.password);
        std::string reason;
        if (utf8_length(password) > kMaxStoredPasswordLength) {
            reason = QT_TRANSLATE_NOOP("Text", "the password is longer than 256 characters");
        } else if (utf8_length(e.username) > kMaxUsernameLength) {
            reason = QT_TRANSLATE_NOOP("Text", "the username is longer than 254 characters");
        } else if (utf8_length(e.url) > kMaxWebsiteLength) {
            reason = QT_TRANSLATE_NOOP("Text", "the website is longer than 512 characters");
        } else if (utf8_length(e.notes) > kMaxNotesLength) {
            reason = QT_TRANSLATE_NOOP("Text", "the notes are longer than 2000 characters");
        } else if (password.empty() && e.url.empty() && e.username.empty() && e.notes.empty()) {
            reason = QT_TRANSLATE_NOOP("Text", "it is empty");
        }
        if (!reason.empty()) {
            out.problems.push_back({line, reason});
            wipe_secret(e.notes);
            continue;
        }
        item.password.reserve(password.size());  // one allocation: no unwiped copy left behind
        item.password.append(password);
        e.has_password = !item.password.empty();
        out.items.push_back(std::move(item));
    }
    csv::wipe_rows(rows);
    return ReadError::None;
}

std::size_t mark_duplicates(std::vector<ImportedItem>& items, const std::vector<Entry>& existing) {
    std::set<std::string> seen;
    for (const Entry& e : existing) {
        seen.insert(duplicate_key(e));
    }
    std::size_t marked = 0;
    for (ImportedItem& item : items) {
        item.duplicate = !seen.insert(duplicate_key(item.details)).second;
        marked += item.duplicate ? 1 : 0;
    }
    return marked;
}

void wipe_items(std::vector<ImportedItem>& items) {
    for (ImportedItem& item : items) {
        wipe_secret(item.password);
        wipe_secret(item.details.notes);
        wipe_secret(item.details.username);
    }
    items.clear();
}

std::string export_header() { return "name,url,username,password,note,folder,tags,favorite\r\n"; }

std::string export_row(const Entry& entry, std::string_view password, std::string_view folder) {
    std::string tags;
    for (const std::string& tag : entry.tags) {
        if (!tags.empty()) {
            tags += "; ";
        }
        tags += tag;
    }
    const std::vector<std::string_view> fields = {entry.title, entry.url,   entry.username,
                                                  password,    entry.notes, folder,
                                                  tags,        entry.favorite ? "1" : ""};
    // Room for every field quoted with every character doubled, so the line never reallocates
    // (which would leave an unwiped copy of the password behind).
    std::size_t room = 16;
    for (const std::string_view field : fields) {
        room += 2 * field.size() + 3;
    }
    std::string line;
    line.reserve(room);
    csv::append_row(line, fields);
    return line;
}

}  // namespace vault::core::transfer
