// VaultSession (M16): creating, unlocking, saving and locking a real, encrypted vault file, in a
// temporary folder made and removed by this test. All data and passwords are synthetic.
//
// Argon2id runs at libsodium's minimum cost (minimum_kdf_cost) so the test stays fast; real
// vaults use default_kdf_cost().
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "check.h"
#include "core/crypto.h"
#include "core/init.h"
#include "core/recovery_code.h"
#include "core/storage.h"
#include "core/vault_session.h"

namespace fs = std::filesystem;
using namespace vault::core;
using session::ErrorCode;

namespace {

const std::string kMaster = "Synthetic-Lighthouse-Pebble-Orchid-51";
const std::string kNewMaster = "Synthetic-Lighthouse-Pebble-Orchid-52";

// Distinctive synthetic strings, so the raw file can be searched for them.
const std::string kTitle = "QuokkaTitleMarker";
const std::string kUsername = "quokka_user_marker";
const std::string kNotes = "QuokkaNotesMarker line";
const std::string kTag = "QuokkaTagMarker";
const std::string kWebsite = "https://quokka-site-marker.example";
const std::string kPasswordOne = "QuokkaPasswordMarker-One-17";
const std::string kPasswordTwo = "QuokkaPasswordMarker-Two-29";
const std::string kCategoryName = "QuokkaCategoryMarker";
const std::string kPresetName = "QuokkaPresetMarker";

crypto::KdfCost cheap() { return crypto::minimum_kdf_cost(); }

// A fresh folder under the system's temp folder with a random name; removed when the test ends.
class TempDir {
public:
    TempDir() {
        const storage::RecordId random = storage::new_record_id();
        std::string name = "vault-session-test-";
        const char* hex = "0123456789abcdef";
        for (const unsigned char byte : random) {
            name += hex[byte >> 4];
            name += hex[byte & 0x0F];
        }
        path_ = fs::temp_directory_path() / name;
        std::error_code error;
        created_ = fs::create_directory(path_, error);
    }
    ~TempDir() {
        std::error_code ignored;
        fs::remove_all(path_, ignored);
    }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;

    [[nodiscard]] bool created() const { return created_; }
    [[nodiscard]] fs::path file(const std::string& name) const { return path_ / name; }

private:
    fs::path path_;
    bool created_ = false;
};

std::string read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

bool same_bytes(const SecretBytes& bytes, const std::string& text) {
    return bytes.size() == text.size() && std::equal(text.begin(), text.end(), bytes.data());
}

Category category(std::int64_t id, const std::string& name, const std::string& icon = "folder") {
    Category c;
    c.id = id;
    c.name = name;
    c.icon = icon;
    return c;
}

Entry credential(std::int64_t id, const std::string& title, std::optional<std::int64_t> category_id = std::nullopt) {
    Entry e;
    e.id = id;
    e.title = title;
    e.subtitle = "Synthetic service";
    e.username = "demo_user_" + std::to_string(id);
    e.url = "https://demo" + std::to_string(id) + ".example.com";
    e.notes = "synthetic notes";
    e.category_id = category_id;
    e.tags = {"Demo"};
    e.created_at = 1700000000 + id;
    e.updated_at = 1700000100 + id;
    e.last_used_at = 0;
    return e;
}

std::vector<std::int64_t> entry_ids(const VaultSession& s) {
    std::vector<std::int64_t> ids;
    for (const Entry& e : s.data().entries) {
        ids.push_back(e.id);
    }
    return ids;
}

std::vector<std::int64_t> category_ids(const VaultSession& s) {
    std::vector<std::int64_t> ids;
    for (const Category& c : s.data().categories) {
        ids.push_back(c.id);
    }
    return ids;
}

// Entries have no password field at all since M16 part 2; this stays as a reminder of the rule.
bool no_password_in_memory(const VaultSession& /*s*/) {
    return true;
}

bool password_is(VaultSession& s, std::int64_t id, const std::string& expected) {
    SecretBytes out;
    return s.password_of(id, out).ok() && same_bytes(out, expected);
}

ErrorCode password_error(VaultSession& s, std::int64_t id) {
    SecretBytes out(3);
    const session::Status status = s.password_of(id, out);
    return out.empty() ? status.code() : ErrorCode::Failed;  // out must be emptied on failure
}

// Closes and opens again: everything checked afterwards really came from the file.
bool reopen(VaultSession& s, const fs::path& path, const std::string& master = kMaster) {
    s.lock();
    return s.unlock(path, master).ok();
}

// How many passwords the file holds (read with a plain storage connection; the session must be
// locked, since it holds the file exclusively).
std::int64_t secrets_in_file(const fs::path& path) {
    storage::Database db;
    if (!storage::Database::open(path, db).ok()) {
        return -1;
    }
    storage::Statement statement;
    if (!db.prepare("SELECT count(*) FROM secrets", statement).ok() ||
        statement.step() != storage::Statement::Step::Row) {
        return -1;
    }
    return statement.column_int64(0);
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

GeneratorPreset preset(const std::string& name, GeneratorPreset::Kind kind, int length) {
    GeneratorPreset p;
    p.name = name;
    p.kind = kind;
    p.options.length = length;
    p.options.custom_symbols = "!#%";
    p.passphrase.words = 6;
    p.passphrase.separator = "-";
    p.pin.digits = 8;
    p.word_list = 1;
    return p;
}

bool same_preset(const GeneratorPreset& a, const GeneratorPreset& b) {
    return a.name == b.name && a.kind == b.kind && a.options.length == b.options.length &&
           a.options.custom_symbols == b.options.custom_symbols && a.passphrase.words == b.passphrase.words &&
           a.passphrase.separator == b.passphrase.separator && a.pin.digits == b.pin.digits &&
           a.word_list == b.word_list;
}

}  // namespace

int main() {
    CHECK(initialize());
    TempDir dir;
    CHECK(dir.created());
    const fs::path path = dir.file("vault.db");
    const std::vector<Category> starting = {category(1, "Personal", "user"), category(2, "Work", "briefcase")};

    // --- Create, then unlock ---
    {
        CHECK(!VaultSession::exists(path));
        VaultSession s;
        CHECK(!s.is_unlocked());
        const session::Status created = s.create(path, kMaster, cheap(), Settings{}, starting);
        CHECK(created.ok());
        CHECK(s.is_unlocked() && s.holds_key() && s.path() == path);
        CHECK(VaultSession::exists(path));
        CHECK((category_ids(s) == std::vector<std::int64_t>{1, 2}));
        CHECK(s.data().entries.empty());

        // A second create on the same path: refused, from another session and from this one.
        VaultSession other;
        CHECK(other.create(path, kMaster, cheap(), Settings{}, {}).code() == ErrorCode::AlreadyExists);
        CHECK(s.create(path, kMaster, cheap(), Settings{}, {}).code() == ErrorCode::AlreadyUnlocked);
        CHECK(s.unlock(path, kMaster).code() == ErrorCode::AlreadyUnlocked);

        CHECK(reopen(s, path));
        CHECK((category_ids(s) == std::vector<std::int64_t>{1, 2}));
        CHECK(s.data().categories[1].name == "Work" && s.data().categories[1].icon == "briefcase");
        CHECK(same_settings(s.settings(), Settings{}));
        CHECK(s.presets().empty());
        s.lock();
        CHECK(other.create(path, kMaster, cheap(), Settings{}, {}).code() == ErrorCode::AlreadyExists);
    }

    // --- Refusals when opening ---
    {
        VaultSession s;
        CHECK(s.unlock(path, kNewMaster).code() == ErrorCode::WrongPasswordOrDamaged);
        CHECK(!s.is_unlocked() && !s.holds_key() && s.data().categories.empty());
        CHECK(s.unlock(path, "").code() != ErrorCode::None);
        CHECK(s.unlock(dir.file("missing.db"), kMaster).code() == ErrorCode::FileMissing);
        CHECK(!VaultSession::exists(dir.file("missing.db")));

        // A file that isn't a VAULT: damaged, and left as it was.
        const fs::path junk = dir.file("junk.db");
        {
            std::ofstream out(junk, std::ios::binary);
            out << std::string(4096, 'x');
        }
        CHECK(s.unlock(junk, kMaster).code() == ErrorCode::Damaged);
        CHECK(read_file(junk) == std::string(4096, 'x'));

        // Bad arguments to create: nothing is left behind.
        const fs::path bad = dir.file("bad.db");
        CHECK(s.create(bad, "", cheap(), Settings{}, {}).code() == ErrorCode::Invalid);
        CHECK(s.create(bad, kMaster, cheap(), Settings{}, {category(1, "A"), category(1, "B")}).code() ==
              ErrorCode::Invalid);
        CHECK(s.create(bad, kMaster, cheap(), Settings{}, {category(0, "A")}).code() == ErrorCode::Invalid);
        CHECK(s.create(bad, kMaster, crypto::KdfCost{0, 0}, Settings{}, {}).code() == ErrorCode::Invalid);
        CHECK(s.create(bad, kMaster, cheap(), Settings{}, {category(1, std::string(500, 'n'))}).code() ==
              ErrorCode::Invalid);
        CHECK(!VaultSession::exists(bad));
        CHECK(!s.is_unlocked());

        // Missing parent folders are created.
        const fs::path nested = dir.file("a") / "b" / "vault.db";
        CHECK(s.create(nested, kMaster, cheap(), Settings{}, {}).ok());
        s.lock();
        CHECK(VaultSession::exists(nested));
    }

    // --- Credentials ---
    {
        VaultSession s;
        CHECK(s.unlock(path, kMaster).ok());
        CHECK(s.next_credential_id() == 1);

        // Add #1 with a password. The password text in `details` is ignored: only the argument
        // counts, and nothing is kept in memory.
        Entry one = credential(1, "First", 1);
        CHECK(s.save_credential(one, std::string_view(kPasswordOne)).ok());
        CHECK(s.find_credential(1) != nullptr && s.find_credential(1)->has_password);
        CHECK(no_password_in_memory(s));
        // Add #2 without one: new credentials go to the top of "My order".
        Entry two = credential(2, "Second");
        two.has_password = true;  // ignored: the session decides from what it stores
        CHECK(s.save_credential(two, std::nullopt).ok());
        CHECK(!s.find_credential(2)->has_password);
        CHECK((entry_ids(s) == std::vector<std::int64_t>{2, 1}));
        // Add #3 in the middle (as Undo of a delete would), #4 past the end (= last).
        CHECK(s.save_credential(credential(3, "Third"), std::string_view("synthetic-three"), 1).ok());
        CHECK(s.save_credential(credential(4, "Fourth"), std::nullopt, 99).ok());
        CHECK((entry_ids(s) == std::vector<std::int64_t>{2, 3, 1, 4}));
        CHECK(s.next_credential_id() == 5);

        CHECK(reopen(s, path));
        CHECK((entry_ids(s) == std::vector<std::int64_t>{2, 3, 1, 4}));
        CHECK(no_password_in_memory(s));
        CHECK(s.find_credential(1)->has_password && !s.find_credential(2)->has_password &&
              s.find_credential(3)->has_password && !s.find_credential(4)->has_password);
        const Entry& loaded = *s.find_credential(1);
        CHECK(loaded.title == "First" && loaded.username == "demo_user_1" && loaded.category_id == 1 &&
              loaded.tags == std::vector<std::string>{"Demo"} && loaded.created_at == 1700000001);
        CHECK(password_is(s, 1, kPasswordOne));
        CHECK(password_is(s, 3, "synthetic-three"));
        CHECK(password_error(s, 2) == ErrorCode::NoPassword);
        CHECK(password_error(s, 99) == ErrorCode::NotFound);

        // Update the details only: the password is kept.
        Entry renamed = *s.find_credential(1);
        renamed.title = "First renamed";
        renamed.favorite = true;
        CHECK(s.save_credential(renamed, std::nullopt).ok());
        CHECK(reopen(s, path));
        CHECK(s.find_credential(1)->title == "First renamed" && s.find_credential(1)->favorite);
        CHECK(s.find_credential(1)->has_password && password_is(s, 1, kPasswordOne));
        CHECK((entry_ids(s) == std::vector<std::int64_t>{2, 3, 1, 4}));  // kept its place

        // Saving an element of data() itself (aliasing) works.
        CHECK(s.save_credential(*s.find_credential(1), std::nullopt).ok());
        CHECK(s.find_credential(1)->title == "First renamed");

        // Change the password.
        CHECK(s.save_credential(*s.find_credential(1), std::string_view(kPasswordTwo)).ok());
        CHECK(reopen(s, path));
        CHECK(password_is(s, 1, kPasswordTwo));
        // Give #2 a password, keeping its details.
        CHECK(s.save_credential(*s.find_credential(2), std::string_view("synthetic-two")).ok());
        CHECK(reopen(s, path));
        CHECK(s.find_credential(2)->has_password && password_is(s, 2, "synthetic-two"));

        // Clear #1's password: has_password false, the secret gone from the file.
        CHECK(s.save_credential(*s.find_credential(1), std::string_view()).ok());
        CHECK(!s.find_credential(1)->has_password);
        s.lock();
        CHECK(secrets_in_file(path) == 3);  // #2 and #3, and #1's previous password (D1: kept when it was changed)
        CHECK(s.unlock(path, kMaster).ok());
        CHECK(!s.find_credential(1)->has_password);
        CHECK(password_error(s, 1) == ErrorCode::NoPassword);
        // Clearing a password that isn't there is fine.
        CHECK(s.save_credential(*s.find_credential(4), std::string_view()).ok());

        // Delete #3: its secret goes with it.
        CHECK(s.delete_credential(3).ok());
        CHECK(s.delete_credential(3).code() == ErrorCode::NotFound);
        CHECK(s.find_credential(3) == nullptr);
        s.lock();
        CHECK(secrets_in_file(path) == 2);  // #2's, and #1's previous password
        CHECK(s.unlock(path, kMaster).ok());
        CHECK((entry_ids(s) == std::vector<std::int64_t>{2, 1, 4}));

        // Refused values change nothing.
        Entry too_long = *s.find_credential(2);
        too_long.title = std::string(10000, 't');
        CHECK(s.save_credential(too_long, std::nullopt).code() == ErrorCode::Invalid);
        CHECK(s.save_credential(*s.find_credential(2), std::string_view("bad\xFF")).code() == ErrorCode::Invalid);
        CHECK(s.save_credential(credential(0, "Zero"), std::nullopt).code() == ErrorCode::Invalid);
        CHECK(s.find_credential(2)->title == "Second" && password_is(s, 2, "synthetic-two"));
        CHECK(entry_ids(s).size() == 3);

        // "My order".
        CHECK(s.save_credential_order({4, 2, 1}).ok());
        CHECK((entry_ids(s) == std::vector<std::int64_t>{4, 2, 1}));
        CHECK(s.save_credential_order({4, 2}).code() == ErrorCode::Invalid);        // one missing
        CHECK(s.save_credential_order({4, 2, 2}).code() == ErrorCode::Invalid);     // twice
        CHECK(s.save_credential_order({4, 2, 1, 9}).code() == ErrorCode::Invalid);  // unknown
        CHECK(reopen(s, path));
        CHECK((entry_ids(s) == std::vector<std::int64_t>{4, 2, 1}));
        CHECK(s.save_credential(credential(5, "Fifth"), std::nullopt).ok());  // at the top
        CHECK(s.save_credential_order({2, 1, 5, 4}).ok());
        CHECK(reopen(s, path));
        CHECK((entry_ids(s) == std::vector<std::int64_t>{2, 1, 5, 4}));
        s.lock();
    }

    // --- Several credentials at once (X1): all or nothing ---
    {
        const fs::path many = dir.file("many.db");
        VaultSession s;
        CHECK(s.create(many, kMaster, cheap(), Settings{}, starting).ok());
        for (std::int64_t id = 1; id <= 4; ++id) {
            CHECK(s.save_credential(credential(id, "Many " + std::to_string(id), 1), std::string_view(kPasswordOne),
                                    VaultSession::kAtEnd).ok());
        }
        // Move #2 and #4 to Work and make them favourites, in one step.
        std::vector<Entry> changed = {*s.find_credential(2), *s.find_credential(4)};
        for (Entry& e : changed) {
            e.category_id = 2;
            e.favorite = true;
        }
        CHECK(s.save_credentials(changed).ok());
        CHECK(s.find_credential(2)->category_id == 2 && s.find_credential(4)->favorite);
        CHECK(s.find_credential(1)->category_id == 1);
        CHECK((entry_ids(s) == std::vector<std::int64_t>{1, 2, 3, 4}));  // places kept
        // Refused as a whole: an unknown id, or one listed twice. Nothing changes.
        Entry ghost = credential(99, "Ghost", 2);
        Entry back = *s.find_credential(1);
        back.category_id = 2;
        CHECK(s.save_credentials({back, ghost}).code() == ErrorCode::NotFound);
        CHECK(s.save_credentials({back, back}).code() == ErrorCode::Invalid);
        CHECK(s.find_credential(1)->category_id == 1);
        CHECK(s.delete_credentials({1, 99}).code() == ErrorCode::NotFound);
        CHECK(s.delete_credentials({1, 1}).code() == ErrorCode::Invalid);
        CHECK(s.data().entries.size() == 4);
        // Passwords are untouched by save_credentials.
        CHECK(password_is(s, 2, kPasswordOne) && password_is(s, 4, kPasswordOne));
        // Delete #1 and #3 with their passwords.
        CHECK(s.delete_credentials({3, 1}).ok());
        CHECK((entry_ids(s) == std::vector<std::int64_t>{2, 4}));
        CHECK(reopen(s, many));
        CHECK((entry_ids(s) == std::vector<std::int64_t>{2, 4}));
        CHECK(s.find_credential(2)->category_id == 2 && s.find_credential(2)->favorite);
        CHECK(password_is(s, 4, kPasswordOne));
        s.lock();
        CHECK(secrets_in_file(many) == 2);  // #1's and #3's passwords went with them
        CHECK(s.delete_credentials({2}).code() == ErrorCode::NotUnlocked);
    }

    // --- Categories ---
    {
        VaultSession s;
        CHECK(s.unlock(path, kMaster).ok());
        CHECK(s.next_category_id() == 3);
        // Add (last by default), add at the top, rename.
        CHECK(s.save_category(category(3, "Finance", "wallet")).ok());
        CHECK(s.save_category(category(4, "Travel", "plane"), 0).ok());
        CHECK((category_ids(s) == std::vector<std::int64_t>{4, 1, 2, 3}));
        Category work = *s.find_category(2);
        work.name = "Office";
        work.icon = "building";
        CHECK(s.save_category(work).ok());
        CHECK(s.save_category(category(5, std::string(200, 'x'))).code() == ErrorCode::Invalid);
        CHECK(s.save_category(category(-1, "Negative")).code() == ErrorCode::Invalid);
        CHECK(reopen(s, path));
        CHECK((category_ids(s) == std::vector<std::int64_t>{4, 1, 2, 3}));
        CHECK(s.find_category(2)->name == "Office" && s.find_category(2)->icon == "building");
        CHECK(s.find_category(3)->name == "Finance");

        // Reorder.
        CHECK(s.save_category_order({3, 1, 2, 4}).ok());
        CHECK(s.save_category_order({3, 1}).code() == ErrorCode::Invalid);
        CHECK(reopen(s, path));
        CHECK((category_ids(s) == std::vector<std::int64_t>{3, 1, 2, 4}));

        // Delete, keeping its credentials (they become uncategorized). Category 1 is also the
        // default for new credentials: that setting is cleared with it.
        Settings with_default = s.settings();
        with_default.default_category = 1;
        CHECK(s.save_settings(with_default).ok());
        CHECK(s.find_credential(1)->category_id == 1);
        CHECK(s.delete_category(1, CategoryCredentials::KeepUncategorized).ok());
        CHECK(s.delete_category(1, CategoryCredentials::KeepUncategorized).code() == ErrorCode::NotFound);
        CHECK(!s.find_credential(1)->category_id && !s.settings().default_category);
        CHECK(reopen(s, path));
        CHECK((category_ids(s) == std::vector<std::int64_t>{3, 2, 4}));
        CHECK(s.find_credential(1) != nullptr && !s.find_credential(1)->category_id);
        CHECK(!s.settings().default_category);
        CHECK(s.find_credential(1)->updated_at == 1700000101);  // not counted as an edit

        // Delete with its credentials (and their passwords).
        Entry filed = *s.find_credential(2);
        filed.category_id = 4;
        CHECK(s.save_credential(filed, std::nullopt).ok());
        CHECK(s.delete_category(4, CategoryCredentials::Delete).ok());
        CHECK(s.find_credential(2) == nullptr);
        CHECK((entry_ids(s) == std::vector<std::int64_t>{1, 5, 4}));
        s.lock();
        CHECK(secrets_in_file(path) == 1);  // #2's password went with it; #1's previous one stays
        CHECK(s.unlock(path, kMaster).ok());
        CHECK((category_ids(s) == std::vector<std::int64_t>{3, 2}));
        CHECK((entry_ids(s) == std::vector<std::int64_t>{1, 5, 4}));
        s.lock();
    }

    // --- Settings and presets ---
    {
        VaultSession s;
        CHECK(s.unlock(path, kMaster).ok());
        Settings custom;
        custom.auto_lock_minutes = 15;
        custom.lock_warning_seconds = 30;
        custom.lock_from_unlock = false;
        custom.lock_with_windows = false;
        custom.clipboard_seconds = 60;
        custom.default_category = 3;
        custom.reveal_hide_seconds = 60;
        custom.lock_on_minimize = true;
        custom.remember_searches = false;
        custom.recent_generations = false;
        custom.recent_minutes = 15;
        custom.generator_preset = "Memorable";
        custom.password_length = 32;
        custom.passphrase_words = 7;
        custom.show_tooltips = false;
        custom.show_website_icons = false;
        CHECK(same_settings(sanitized(custom), custom));  // every value is a real choice
        CHECK(s.save_settings(custom).ok());
        CHECK(same_settings(s.settings(), custom));
        CHECK(reopen(s, path));
        CHECK(same_settings(s.settings(), custom));
        // What is stored is sanitized.
        Settings odd = custom;
        odd.auto_lock_minutes = 7;
        CHECK(s.save_settings(odd).ok());
        CHECK(s.settings().auto_lock_minutes == sanitized(odd).auto_lock_minutes);

        // Presets: replace semantics, sorted by name.
        const GeneratorPreset bank = preset("Bank", GeneratorPreset::Kind::Characters, 24);
        const GeneratorPreset words = preset("Alpha words", GeneratorPreset::Kind::Words, 20);
        CHECK(s.save_presets({bank, words}).ok());
        CHECK(reopen(s, path));
        CHECK(s.presets().size() == 2);
        CHECK(s.presets().size() == 2 && same_preset(s.presets()[0], words) && same_preset(s.presets()[1], bank));
        const GeneratorPreset pin = preset("PIN rule", GeneratorPreset::Kind::Pin, 12);
        CHECK(s.save_presets({pin}).ok());
        CHECK(reopen(s, path));
        CHECK(s.presets().size() == 1 && same_preset(s.presets()[0], pin));
        GeneratorPreset broken = pin;
        broken.name = std::string(500, 'p');
        CHECK(s.save_presets({bank, broken}).code() == ErrorCode::Invalid);
        CHECK(s.presets().size() == 1);  // nothing changed
        CHECK(s.save_presets({}).ok());
        CHECK(reopen(s, path));
        CHECK(s.presets().empty());

        // Website icons (W2): kept encrypted, one per site, replaced in place, all deleted at once.
        CHECK(s.site_icons().empty());
        site_icon::SiteIcon github;
        github.host = "github.com";
        github.checked_at = 1'800'000'000;
        github.png = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A, 7, 7};
        site_icon::SiteIcon none;
        none.host = "example.org";
        none.checked_at = 1'800'000'100;  // asked; it had no icon
        CHECK(s.save_site_icon(github).ok());
        CHECK(s.save_site_icon(none).ok());
        CHECK(reopen(s, path));
        CHECK(s.site_icons().size() == 2);
        CHECK(s.site_icons().count("github.com") == 1 && s.site_icons().at("github.com").png == github.png);
        CHECK(s.site_icons().count("example.org") == 1 && s.site_icons().at("example.org").png.empty());
        github.checked_at += 60;
        github.png.push_back(8);
        CHECK(s.save_site_icon(github).ok());  // the same site again: replaced, not added
        CHECK(reopen(s, path));
        CHECK(s.site_icons().size() == 2 && s.site_icons().at("github.com").png == github.png);
        site_icon::SiteIcon local;
        local.host = "printer.local";
        CHECK(s.save_site_icon(local).code() == ErrorCode::Invalid);
        CHECK(s.site_icons().size() == 2);
        CHECK(s.delete_site_icons().ok());
        CHECK(s.site_icons().empty());
        CHECK(reopen(s, path));
        CHECK(s.site_icons().empty());
        CHECK(s.save_site_icon(none).ok());
        s.lock();
        CHECK(s.site_icons().empty());  // nothing kept while locked
        CHECK(s.save_site_icon(none).code() == ErrorCode::NotUnlocked);
        CHECK(reopen(s, path));
        CHECK(s.site_icons().size() == 1);

        // Banners (W3): the same, in their own records.
        site_icon::SiteBanner banner;
        banner.host = "github.com";
        banner.checked_at = 1'800'000'000;
        banner.jpeg = {0xFF, 0xD8, 0xFF, 0xE0, 5, 6};
        CHECK(s.save_site_banner(banner).ok());
        banner.jpeg.push_back(7);
        CHECK(s.save_site_banner(banner).ok());  // replaced, not added
        CHECK(reopen(s, path));
        CHECK(s.site_banners().size() == 1 && s.site_banners().at("github.com").jpeg == banner.jpeg);
        CHECK(s.site_icons().size() == 1);  // icons and banners don't mix
        CHECK(s.delete_site_icons().ok());   // both go
        CHECK(reopen(s, path));
        CHECK(s.site_banners().empty() && s.site_icons().empty());
        s.lock();
    }

    // --- Changing the master password ---
    {
        VaultSession s;
        CHECK(s.unlock(path, kMaster).ok());
        const std::vector<std::int64_t> before = entry_ids(s);
        CHECK(s.change_master_password(kNewMaster, kNewMaster, cheap()).code() == ErrorCode::WrongPasswordOrDamaged);
        CHECK(s.change_master_password(kMaster, "", cheap()).code() == ErrorCode::Invalid);
        CHECK(s.save_credential(*s.find_credential(1), std::string_view(kPasswordOne)).ok());
        CHECK(s.change_master_password(kMaster, kNewMaster, cheap()).ok());
        CHECK(s.is_unlocked() && password_is(s, 1, kPasswordOne));  // the session carries on
        s.lock();
        CHECK(s.unlock(path, kMaster).code() == ErrorCode::WrongPasswordOrDamaged);
        CHECK(s.unlock(path, kNewMaster).ok());
        CHECK(entry_ids(s) == before);
        CHECK(password_is(s, 1, kPasswordOne));
        CHECK(s.find_category(3) != nullptr && s.settings().default_category == 3);
        // And back, so the rest of the test uses kMaster.
        CHECK(s.change_master_password(kNewMaster, kMaster, cheap()).ok());
        s.lock();
    }

    // --- lock() ---
    {
        VaultSession s;
        CHECK(s.unlock(path, kMaster).ok());
        CHECK(!s.data().entries.empty() && s.holds_key());
        s.lock();
        CHECK(!s.is_unlocked() && !s.holds_key());
        CHECK(s.data().entries.empty() && s.data().categories.empty() && s.presets().empty());
        CHECK(same_settings(s.settings(), Settings{}));
        CHECK(s.path().empty());
        CHECK(s.find_credential(1) == nullptr);
        CHECK(s.save_credential(credential(9, "Nine"), std::nullopt).code() == ErrorCode::NotUnlocked);
        CHECK(s.delete_credential(1).code() == ErrorCode::NotUnlocked);
        CHECK(s.save_category(category(9, "Nine")).code() == ErrorCode::NotUnlocked);
        CHECK(s.save_settings(Settings{}).code() == ErrorCode::NotUnlocked);
        CHECK(s.save_presets({}).code() == ErrorCode::NotUnlocked);
        CHECK(s.save_credential_order({}).code() == ErrorCode::NotUnlocked);
        CHECK(s.change_master_password(kMaster, kNewMaster, cheap()).code() == ErrorCode::NotUnlocked);
        CHECK(password_error(s, 1) == ErrorCode::NotUnlocked);
        s.lock();  // twice is fine
        CHECK(s.unlock(path, kMaster).ok());  // and it opens again
    }

    // --- One owner at a time ---
    {
        VaultSession first;
        CHECK(first.unlock(path, kMaster).ok());
        VaultSession second;
        CHECK(second.unlock(path, kMaster).code() == ErrorCode::InUse);
        CHECK(!second.is_unlocked() && !second.holds_key());
        // A plain storage connection is turned away too (another program).
        storage::Database raw;
        CHECK(storage::Database::open(path, raw).code() == storage::ErrorCode::Busy);
        CHECK(first.is_unlocked() && password_is(first, 1, kPasswordOne));  // the first is unaffected
        first.lock();
        CHECK(second.unlock(path, kMaster).ok());
        CHECK(first.unlock(path, kMaster).code() == ErrorCode::InUse);
        second.lock();
    }

    // --- Recovery key (R6) ---
    {
        const auto as_view = [](const SecretBytes& bytes) {
            return std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        };
        const std::string kRecoveredMaster = "Synthetic-Lighthouse-Pebble-Orchid-53";
        SecretBytes code;
        {
            VaultSession s;
            CHECK(!VaultSession::recovery_key_exists(path));
            CHECK(s.recover(path, "00000000000000000000000000000000", kNewMaster, cheap()).code() ==
                  ErrorCode::NoRecoveryKey);
            CHECK(!s.is_unlocked());
            CHECK(s.unlock(path, kMaster).ok());
            CHECK(!s.has_recovery_key());

            // Setting one up needs the current master password.
            CHECK(s.make_recovery_key(kNewMaster, cheap(), code).code() == ErrorCode::WrongPasswordOrDamaged);
            CHECK(code.empty() && !s.has_recovery_key() && !s.recovery_key_pending());
            CHECK(s.save_recovery_key().code() == ErrorCode::NotFound);  // nothing made yet

            // Made but cancelled: nothing is written.
            SecretBytes cancelled;
            CHECK(s.make_recovery_key(kMaster, cheap(), cancelled).ok());
            CHECK(s.recovery_key_pending() && !s.has_recovery_key());
            s.discard_recovery_key();
            CHECK(!s.recovery_key_pending());
            CHECK(s.save_recovery_key().code() == ErrorCode::NotFound);
            // Made, then locked before saving: nothing is written either.
            CHECK(s.make_recovery_key(kMaster, cheap(), cancelled).ok());
            s.lock();
            CHECK(!VaultSession::recovery_key_exists(path));
            CHECK(s.unlock(path, kMaster).ok());
            CHECK(!s.recovery_key_pending() && !s.has_recovery_key());
            CHECK(s.save_recovery_key().code() == ErrorCode::NotFound);
            s.lock();
            CHECK(s.recover(path, as_view(cancelled), kNewMaster, cheap()).code() == ErrorCode::NoRecoveryKey);
            CHECK(s.unlock(path, kMaster).ok());

            // Made and saved.
            CHECK(s.make_recovery_key(kMaster, cheap(), code).ok());
            CHECK(code.size() == recovery::kCodeChars);
            CHECK(s.save_recovery_key().ok());
            CHECK(s.has_recovery_key() && !s.recovery_key_pending());
            s.lock();
            CHECK(!s.has_recovery_key());  // false while locked
        }
        CHECK(VaultSession::recovery_key_exists(path));
        {
            VaultSession s;
            // The recovery code is not a master password, and the master password is not a code.
            CHECK(s.unlock(path, as_view(code)).code() == ErrorCode::WrongPasswordOrDamaged);
            CHECK(s.recover(path, kMaster, kRecoveredMaster, cheap()).code() == ErrorCode::WrongPasswordOrDamaged);
            // A wrong code (one character changed): refused, nothing changes.
            std::string wrong(as_view(code));
            wrong[5] = wrong[5] == 'A' ? 'B' : 'A';
            CHECK(s.recover(path, wrong, kRecoveredMaster, cheap()).code() == ErrorCode::WrongPasswordOrDamaged);
            CHECK(!s.is_unlocked() && !s.holds_key());
            CHECK(s.recover(path, as_view(code), "", cheap()).code() == ErrorCode::Invalid);
            CHECK(s.unlock(path, kMaster).ok());  // the old password still works after all that
            CHECK(s.has_recovery_key());
            s.lock();

            // The right code: the vault opens, and the new master password replaces the old one.
            CHECK(s.recover(path, as_view(code), kRecoveredMaster, cheap()).ok());
            CHECK(s.is_unlocked() && s.has_recovery_key());
            CHECK(password_is(s, 1, kPasswordOne));  // the data is all there
            s.lock();
            CHECK(s.unlock(path, kMaster).code() == ErrorCode::WrongPasswordOrDamaged);
            CHECK(s.unlock(path, kRecoveredMaster).ok());
            CHECK(password_is(s, 1, kPasswordOne));

            // Changing the master password leaves the recovery key working.
            CHECK(s.change_master_password(kRecoveredMaster, kMaster, cheap()).ok());
            s.lock();
            CHECK(s.recover(path, as_view(code), kMaster, cheap()).ok());

            // Replacing, but cancelled: the old code keeps working.
            SecretBytes second;
            CHECK(s.make_recovery_key(kMaster, cheap(), second).ok());
            s.discard_recovery_key();
            s.lock();
            CHECK(s.recover(path, as_view(code), kMaster, cheap()).ok());

            // A new recovery key replaces the old: the old code stops working.
            CHECK(s.make_recovery_key(kMaster, cheap(), second).ok());
            CHECK(as_view(second) != as_view(code));
            CHECK(s.save_recovery_key().ok());
            s.lock();
            CHECK(s.recover(path, as_view(code), kMaster, cheap()).code() == ErrorCode::WrongPasswordOrDamaged);
            CHECK(s.recover(path, as_view(second), kMaster, cheap()).ok());

            // Removing it needs the master password: a wrong one changes nothing.
            CHECK(s.remove_recovery_key(kNewMaster).code() == ErrorCode::WrongPasswordOrDamaged);
            CHECK(s.has_recovery_key());
            CHECK(s.remove_recovery_key("").code() != ErrorCode::None);
            CHECK(s.has_recovery_key());
            s.lock();
            CHECK(VaultSession::recovery_key_exists(path));  // still there on disk
            CHECK(s.unlock(path, kMaster).ok());
            // With it: no code works any more, the master password still does.
            CHECK(s.remove_recovery_key(kMaster).ok());
            CHECK(!s.has_recovery_key());
            CHECK(s.remove_recovery_key(kMaster).ok());  // twice is fine
            s.lock();
            CHECK(!VaultSession::recovery_key_exists(path));
            CHECK(s.recover(path, as_view(second), kMaster, cheap()).code() == ErrorCode::NoRecoveryKey);
            CHECK(s.unlock(path, kMaster).ok());
            CHECK(s.make_recovery_key(kMaster, cheap(), code).ok() && s.save_recovery_key().ok());  // for the next check
            s.lock();
        }

        // A damaged recovery row never blocks the master password.
        {
            storage::Database raw;
            CHECK(storage::Database::open(path, raw).ok());
            storage::RecoveryWrap broken;
            broken.kdf_algorithm = 99;  // not Argon2id
            broken.kdf_ops_limit = 1;
            broken.kdf_mem_limit = 8192;
            broken.kdf_salt = storage::Bytes(16, 1);
            broken.wrapped_key = storage::Bytes(73, 2);
            CHECK(raw.write_recovery(broken).ok());
        }
        {
            VaultSession s;
            CHECK(s.unlock(path, kMaster).ok());
            CHECK(!s.has_recovery_key());  // counts as none
            CHECK(s.recover(path, as_view(code), kMaster, cheap()).code() == ErrorCode::AlreadyUnlocked);
            s.lock();
            CHECK(s.recover(path, as_view(code), kMaster, cheap()).code() == ErrorCode::Damaged);
            CHECK(s.unlock(path, kMaster).ok());
            CHECK(s.remove_recovery_key(kMaster).ok());
            s.lock();
        }

        // The two wraps can't stand in for each other, even with the same secret and settings.
        {
            crypto::KdfParams params;
            crypto::Bytes wrapped;
            crypto::SecureKey key;
            CHECK(crypto::create_vault_key(kMaster, cheap(), params, wrapped, key).ok());
            crypto::SecureKey out;
            CHECK(crypto::unlock_vault_key(kMaster, params, wrapped, out, crypto::KeyUse::Recovery).code() ==
                  crypto::ErrorCode::WrongPasswordOrDamaged);
            CHECK(crypto::rewrap_vault_key(key, kMaster, cheap(), params, wrapped, crypto::KeyUse::Recovery).ok());
            CHECK(crypto::unlock_vault_key(kMaster, params, wrapped, out).code() ==
                  crypto::ErrorCode::WrongPasswordOrDamaged);
            CHECK(crypto::unlock_vault_key(kMaster, params, wrapped, out, crypto::KeyUse::Recovery).ok());
            CHECK(out.equals(key));
        }
    }

    // --- Nothing readable on disk ---
    {
        const fs::path secret_path = dir.file("private.db");
        VaultSession s;
        CHECK(s.create(secret_path, kMaster, cheap(), Settings{}, {category(1, kCategoryName)}).ok());
        Entry marked = credential(1, kTitle, 1);
        marked.username = kUsername;
        marked.notes = kNotes;
        marked.url = kWebsite;
        marked.tags = {kTag};
        CHECK(s.save_credential(marked, std::string_view(kPasswordOne)).ok());
        CHECK(s.save_presets({preset(kPresetName, GeneratorPreset::Kind::Characters, 20)}).ok());
        Entry renamed = marked;
        renamed.title = kTitle + "2";
        CHECK(s.save_credential(renamed, std::string_view(kPasswordTwo)).ok());  // old versions rewritten
        const auto none_of_the_markers = [&](const std::string& bytes) {
            for (const std::string& marker : {kTitle, kUsername, kNotes, kTag, kWebsite, kPasswordOne,
                                              kPasswordTwo, kCategoryName, kPresetName, kMaster}) {
                if (bytes.find(marker) != std::string::npos) {
                    return false;
                }
            }
            return true;
        };
        // While open (the file can be read; SQLite only locks a byte range far past its end)...
        const std::string while_open = read_file(secret_path);
        CHECK(!while_open.empty());
        CHECK(none_of_the_markers(while_open));
        // ...the journal is empty between transactions (no old pages kept)...
        fs::path journal = secret_path;
        journal += "-journal";
        std::error_code error;
        CHECK(!fs::exists(journal, error) || fs::file_size(journal, error) == 0);
        s.lock();
        // ...and after closing.
        const std::string closed = read_file(secret_path);
        CHECK(none_of_the_markers(closed));
        CHECK(!fs::exists(journal, error) || fs::file_size(journal, error) == 0);
        CHECK(s.unlock(secret_path, kMaster).ok());
        CHECK(s.find_credential(1)->title == kTitle + "2" && password_is(s, 1, kPasswordTwo));
        s.lock();
    }

    // --- D1: activity and previous passwords ---
    {
        const fs::path history_path = dir.file("history.db");
        VaultSession s;
        CHECK(s.create(history_path, kMaster, cheap(), Settings{}, {category(1, "Personal")}).ok());
        CHECK(s.save_credential(credential(1, "Demo Mail"), std::string_view("synthetic-pass-1")).ok());
        CHECK(s.history_of(1).empty());  // a new credential: its creation is its created_at

        // Edits, a password change, a move: recorded, and kept across a reopen.
        Entry edited = *s.find_credential(1);
        edited.title = "Demo Mail (work)";
        CHECK(s.save_credential(edited, std::string_view("synthetic-pass-2")).ok());
        Entry moved = *s.find_credential(1);
        moved.category_id = 1;
        CHECK(s.save_credentials({moved}).ok());
        CHECK(s.record_use(1, history::EventKind::CopiedPassword, 1800000000).ok());
        CHECK(s.find_credential(1)->last_used_at == 1800000000);
        CHECK(s.record_use(1, history::EventKind::Moved, 1800000000).code() == ErrorCode::Invalid);  // not a use
        CHECK(reopen(s, history_path));
        const std::vector<history::Event>& log = s.history_of(1);
        CHECK(log.size() == 4);
        CHECK(log.size() == 4 && log[0].kind == history::EventKind::CopiedPassword && log[1].kind == history::EventKind::Moved &&
              log[2].kind == history::EventKind::PasswordChanged && log[3].kind == history::EventKind::Edited &&
              log[3].fields == history::kTitle);

        // The replaced password is kept, encrypted, and reads back.
        CHECK(s.old_password_dates(1).size() == 1);
        SecretBytes old;
        CHECK(s.old_password_of(1, 0, old).ok() && same_bytes(old, "synthetic-pass-1"));
        CHECK(s.old_password_of(1, 1, old).code() == ErrorCode::NotFound && old.empty());

        // Only the newest kMaxOldPasswords are kept.
        for (int i = 3; i < 10; ++i) {
            CHECK(s.save_credential(*s.find_credential(1), std::string_view("synthetic-pass-" + std::to_string(i))).ok());
        }
        CHECK(reopen(s, history_path));
        CHECK(s.old_password_dates(1).size() == history::kMaxOldPasswords);
        CHECK(s.old_password_of(1, 0, old).ok() && same_bytes(old, "synthetic-pass-8"));
        s.lock();
        CHECK(secrets_in_file(history_path) == 1 + history::kMaxOldPasswords);
        CHECK(s.unlock(history_path, kMaster).ok());

        // Keep previous passwords off: none kept, and clearing them all deletes them.
        Settings off = s.settings();
        off.keep_password_history = false;
        CHECK(s.save_settings(off).ok());  // deletes the kept ones too
        CHECK(s.old_password_dates(1).empty());
        CHECK(s.clear_password_history().ok());  // nothing left: still fine
        CHECK(s.save_credential(*s.find_credential(1), std::string_view("synthetic-pass-10")).ok());
        CHECK(s.old_password_dates(1).empty());
        CHECK(reopen(s, history_path));
        CHECK(!s.settings().keep_password_history && s.old_password_dates(1).empty());

        // Clear history; and deleting the credential takes everything with it.
        CHECK(s.clear_history(1).ok() && s.history_of(1).empty());
        Settings on = s.settings();
        on.keep_password_history = true;
        CHECK(s.save_settings(on).ok());
        CHECK(s.save_credential(*s.find_credential(1), std::string_view("synthetic-pass-11")).ok());
        CHECK(!s.history_of(1).empty() && s.old_password_dates(1).size() == 1);
        CHECK(s.delete_credential(1).ok());
        CHECK(s.history_of(1).empty() && s.old_password_dates(1).empty());
        s.lock();
        CHECK(secrets_in_file(history_path) == 0);
        CHECK(s.unlock(history_path, kMaster).ok());
        // A new credential with the same id starts with no activity.
        CHECK(s.save_credential(credential(1, "Demo Bank"), std::string_view("synthetic-pass-12")).ok());
        CHECK(reopen(s, history_path));
        CHECK(s.history_of(1).empty() && s.old_password_dates(1).empty());
        s.lock();
    }

    return vault::test::result();
}
