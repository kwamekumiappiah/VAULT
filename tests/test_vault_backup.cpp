// Backup and restore (B1): VaultSession::make_backup and restore_backup on real, encrypted vault
// files in a temporary folder made and removed by this test. All data and passwords are synthetic.
//
// Argon2id runs at libsodium's minimum cost so the test stays fast.
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

#include "check.h"
#include "core/crypto.h"
#include "core/init.h"
#include "core/storage.h"
#include "core/vault_session.h"

namespace fs = std::filesystem;
using namespace vault::core;
using session::ErrorCode;

namespace {

const std::string kMaster = "Synthetic-Harbour-Lantern-Fig-73";
const std::string kOtherMaster = "Synthetic-Harbour-Lantern-Fig-74";
const std::string kThirdMaster = "Synthetic-Harbour-Lantern-Fig-75";

crypto::KdfCost cheap() { return crypto::minimum_kdf_cost(); }

class TempDir {
public:
    TempDir() {
        const storage::RecordId random = storage::new_record_id();
        std::string name = "vault-backup-test-";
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
    [[nodiscard]] const fs::path& path_for_tests() const { return path_; }

private:
    fs::path path_;
    bool created_ = false;
};

Entry credential(std::int64_t id, const std::string& title) {
    Entry e;
    e.id = id;
    e.title = title;
    e.username = "demo_user_" + std::to_string(id);
    e.url = "https://demo" + std::to_string(id) + ".example.com";
    return e;
}

std::string read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

bool has_title(const VaultSession& s, const std::string& title) {
    for (const Entry& e : s.data().entries) {
        if (e.title == title) {
            return true;
        }
    }
    return false;
}

VaultSession::RestoreSecret with_password(std::string_view password) {
    VaultSession::RestoreSecret secret;
    secret.backup_password = password;
    secret.cost = cheap();
    return secret;
}

}  // namespace

int main() {
    CHECK(initialize());
    TempDir dir;
    CHECK(dir.created());
    const fs::path vault = dir.file("vault.db");
    const fs::path backup = dir.file("VAULT backup.vault");
    const fs::path before = VaultSession::before_restore_path(vault);
    CHECK(before == dir.file("vault-before-restore.db"));

    // --- A backup of a vault with two items ---
    {
        VaultSession s;
        CHECK(s.create(vault, kMaster, cheap(), Settings{}, {}).ok());
        CHECK(s.save_credential(credential(1, "Alpha"), std::string_view("synthetic-alpha-1")).ok());
        CHECK(s.save_credential(credential(2, "Bravo"), std::nullopt).ok());
        CHECK(s.settings().last_backup_at == 0);

        CHECK(s.make_backup(backup, 1'800'000'000).ok());
        CHECK(fs::exists(backup) && !fs::exists(dir.file("VAULT backup.vault.part")));
        CHECK(s.settings().last_backup_at == 1'800'000'000);
        CHECK(s.make_backup(vault, 1'800'000'001).code() == ErrorCode::Invalid);  // never over the vault
        CHECK(s.settings().last_backup_at == 1'800'000'000);

        // A backup over an existing file replaces it.
        const fs::path second = dir.file("second.vault");
        {
            std::ofstream out(second, std::ios::binary);
            out << "an old file the person chose to replace";
        }
        CHECK(s.make_backup(second, 1'800'000'002).ok());
        VaultSession reader;
        CHECK(reader.unlock(second, kMaster).ok() && reader.data().entries.size() == 2);
        reader.lock();

        // Later changes: a third item and a new master password, after the backup.
        CHECK(s.save_credential(credential(3, "Charlie"), std::nullopt).ok());
        CHECK(s.change_master_password(kMaster, kOtherMaster, cheap()).ok());
    }
    // The backup is a vault on its own, with the master password it had then.
    {
        VaultSession s;
        CHECK(s.unlock(backup, kOtherMaster).code() == ErrorCode::WrongPasswordOrDamaged);
        CHECK(s.unlock(backup, kMaster).ok());
        CHECK(s.data().entries.size() == 2 && s.settings().last_backup_at == 1'800'000'000);
        SecretBytes password;
        CHECK(s.password_of(1, password).ok());
        CHECK(std::string(reinterpret_cast<const char*>(password.data()), password.size()) == "synthetic-alpha-1");
        s.lock();
    }
    const std::string backup_bytes = read_file(backup);

    // --- Restoring while unlocked: needs the current master password ---
    {
        VaultSession s;
        CHECK(s.unlock(vault, kOtherMaster).ok());
        VaultSession::RestoreResult items;
        CHECK(s.restore_backup(backup, vault, kMaster, with_password(kMaster), items).code() ==
              ErrorCode::WrongPasswordOrDamaged);  // kMaster isn't the current one any more
        CHECK(items.items == 0 && items.current_password_wrong && s.is_unlocked() && has_title(s, "Charlie"));

        // The backup's password wrong: nothing changes, nothing is left behind.
        CHECK(s.restore_backup(backup, vault, kOtherMaster, with_password(kThirdMaster), items).code() ==
              ErrorCode::WrongPasswordOrDamaged);
        CHECK(!items.current_password_wrong);  // the backup's password this time
        CHECK(!fs::exists(dir.file("vault.db.restore")) && !fs::exists(before));
        CHECK(s.is_unlocked() && has_title(s, "Charlie"));

        // The vault itself as the "backup": refused.
        CHECK(s.restore_backup(vault, vault, kOtherMaster, with_password(kOtherMaster), items).code() ==
              ErrorCode::Invalid);
        CHECK(s.restore_backup(dir.file("missing.vault"), vault, kOtherMaster, with_password(kMaster), items)
                  .code() == ErrorCode::FileMissing);

        // The right ones: the vault is the backup now, the old one kept aside.
        CHECK(s.restore_backup(backup, vault, kOtherMaster, with_password(kMaster), items).ok());
        CHECK(items.items == 2 && s.is_unlocked() && s.path() == vault);
        CHECK(has_title(s, "Alpha") && !has_title(s, "Charlie"));
        CHECK(fs::exists(before) && !fs::exists(dir.file("vault.db.restore")));
        CHECK(read_file(backup) == backup_bytes);  // the backup file itself is untouched
        s.lock();
    }
    // The restored vault opens with the backup's password; the vault set aside with the old one.
    {
        VaultSession s;
        CHECK(s.unlock(vault, kMaster).ok() && s.data().entries.size() == 2);
        s.lock();
        CHECK(s.unlock(before, kOtherMaster).ok() && has_title(s, "Charlie"));
        s.lock();
    }

    // --- Restoring from the Unlock screen (locked): no current password ---
    {
        VaultSession s;
        VaultSession::RestoreResult items;
        CHECK(s.restore_backup(backup, vault, "", with_password(kMaster), items).ok());
        CHECK(items.items == 2 && s.is_unlocked());
        s.lock();

        // With the backup's recovery code: the restored vault gets a new master password.
        CHECK(s.unlock(vault, kMaster).ok());
        SecretBytes code;
        CHECK(s.make_recovery_key(kMaster, cheap(), code).ok());
        CHECK(s.save_recovery_key().ok());
        const fs::path with_key = dir.file("with-key.vault");
        CHECK(s.make_backup(with_key, 1'800'000'100).ok());
        s.lock();

        VaultSession::RestoreSecret secret;
        const std::string code_text(reinterpret_cast<const char*>(code.data()), code.size());
        secret.recovery_code = code_text;
        secret.new_master_password = kThirdMaster;
        secret.cost = cheap();
        CHECK(s.restore_backup(with_key, vault, "", secret, items).ok());
        CHECK(items.items == 2 && s.is_unlocked());
        s.lock();
        CHECK(s.unlock(vault, kThirdMaster).ok());
        s.lock();
        // The backup file itself still opens with its own password.
        CHECK(s.unlock(with_key, kMaster).ok());
        s.lock();

        // A wrong code: refused; an empty new password: refused.
        secret.recovery_code = "00000000000000000000000000000000";
        CHECK(s.restore_backup(with_key, vault, "", secret, items).code() == ErrorCode::WrongPasswordOrDamaged);
        secret.recovery_code = code_text;
        secret.new_master_password = "";
        CHECK(s.restore_backup(with_key, vault, "", secret, items).code() == ErrorCode::Invalid);
        CHECK(s.unlock(vault, kThirdMaster).ok());  // the vault is unchanged
        s.lock();
    }

    // --- A file that isn't a VAULT, or is damaged: refused, the vault unchanged ---
    {
        const fs::path junk = dir.file("junk.vault");
        {
            std::ofstream out(junk, std::ios::binary);
            out << std::string(4096, 'x');
        }
        VaultSession s;
        VaultSession::RestoreResult items;
        CHECK(s.restore_backup(junk, vault, "", with_password(kMaster), items).code() == ErrorCode::Damaged);
        CHECK(read_file(junk) == std::string(4096, 'x'));

        std::string cut = backup_bytes.substr(0, backup_bytes.size() / 2);
        const fs::path broken = dir.file("broken.vault");
        {
            std::ofstream out(broken, std::ios::binary);
            out << cut;
        }
        CHECK(!s.restore_backup(broken, vault, "", with_password(kMaster), items).ok());
        CHECK(!fs::exists(dir.file("vault.db.restore")));
        CHECK(s.unlock(vault, kThirdMaster).ok());  // still the vault from before
        s.lock();
    }

    // --- No vault yet (first-run Setup on a new PC) ---
    {
        const fs::path fresh = dir.file("fresh.db");
        VaultSession s;
        VaultSession::RestoreResult items;
        CHECK(s.restore_backup(backup, fresh, "", with_password(kMaster), items).ok());
        CHECK(items.items == 2 && s.path() == fresh && !fs::exists(VaultSession::before_restore_path(fresh)));
        s.lock();
    }

    // --- The backups list, Switch back and the safety copy (the Backups dialog) ---
    {
        const fs::path home = dir.file("switch.db");
        const fs::path old_backup = dir.file("old.vault");
        const fs::path new_backup = dir.file("new.vault");
        const fs::path safety = VaultSession::before_restore_path(home);
        const auto same_path = [](const std::string& stored, const fs::path& file) {
            return fs::equivalent(fs::u8path(stored), file);
        };
        VaultSession s;
        CHECK(s.create(home, kMaster, cheap(), Settings{}, {}).ok());
        CHECK(s.save_credential(credential(1, "Alpha"), std::nullopt).ok());
        CHECK(s.make_backup(old_backup, 1'800'000'100).ok());  // 1 item
        CHECK(s.settings().backups.size() == 1 && s.settings().backups[0].at == 1'800'000'100);
        CHECK(same_path(s.settings().backups[0].path, old_backup));
        CHECK(s.save_credential(credential(2, "Bravo"), std::nullopt).ok());
        CHECK(s.make_backup(new_backup, 1'800'000'200).ok());  // 2 items
        CHECK(s.make_backup(new_backup, 1'800'000'300).ok());  // the same file again: listed once
        CHECK(s.settings().backups.size() == 2);
        CHECK(s.settings().backups[0].at == 1'800'000'300 && same_path(s.settings().backups[0].path, new_backup));
        CHECK(s.save_credential(credential(3, "Charlie"), std::nullopt).ok());  // 3 items, no backup

        // Restoring the old backup: 1 item, but the list (and last backup time) stay the person's.
        VaultSession::RestoreResult items;
        CHECK(s.restore_backup(old_backup, home, kMaster, with_password(kMaster), items).ok());
        CHECK(items.items == 1 && fs::exists(safety));
        CHECK(s.settings().backups.size() == 2 && s.settings().last_backup_at == 1'800'000'300);

        // Switch back: the safety copy (3 items) returns, and the 1-item vault becomes the copy.
        CHECK(s.restore_backup(safety, home, kMaster, with_password(kMaster), items).ok());
        CHECK(items.items == 3 && has_title(s, "Charlie") && fs::exists(safety));
        // And again: back to the restored backup. Nothing is lost either way.
        CHECK(s.restore_backup(safety, home, kMaster, with_password(kMaster), items).ok());
        CHECK(items.items == 1 && !has_title(s, "Bravo"));
        CHECK(s.restore_backup(safety, home, kMaster, with_password(kMaster), items).ok());
        CHECK(items.items == 3 && s.settings().backups.size() == 2);

        // Forget takes it off the list only; the file stays.
        CHECK(s.forget_backup(s.settings().backups[0].path).ok());
        CHECK(s.settings().backups.size() == 1 && fs::exists(new_backup));
        CHECK(s.forget_backup("not in the list").ok() && s.settings().backups.size() == 1);
        s.lock();
        CHECK(s.forget_backup("x").code() == ErrorCode::NotUnlocked);
        // The list is saved in the vault.
        CHECK(s.unlock(home, kMaster).ok() && s.settings().backups.size() == 1);
        s.lock();

        // Deleting the safety copy.
        CHECK(VaultSession::discard_before_restore(home) && !fs::exists(safety));
        CHECK(VaultSession::discard_before_restore(home));  // nothing there: fine
    }

    // --- Quick file check (peek_file_kind) ---
    {
        const auto write = [&dir](const std::string& name, const std::string& bytes) {
            const fs::path p = dir.file(name);
            std::ofstream out(p, std::ios::binary);
            out << bytes;
            return p;
        };
        CHECK(storage::peek_file_kind(backup) == storage::FileKind::Vault);
        CHECK(storage::peek_file_kind(dir.file("nothing.vault")) == storage::FileKind::Missing);
        CHECK(storage::peek_file_kind(dir.path_for_tests()) == storage::FileKind::Missing);  // a folder
        CHECK(storage::peek_file_kind(write("empty.vault", "")) == storage::FileKind::NotSqlite);
        CHECK(storage::peek_file_kind(write("notes.txt", std::string(200, 'x'))) == storage::FileKind::NotSqlite);
        // A SQLite header with someone else's application id (all zeros).
        std::string other("SQLite format 3", 16);  // the 15 letters and the closing 0
        other.resize(100, '\0');
        CHECK(storage::peek_file_kind(write("other.db", other)) == storage::FileKind::NotVault);
        // VAULT's id ("VALT") but a schema version from the future.
        std::string newer = other;
        newer[68] = 'V'; newer[69] = 'A'; newer[70] = 'L'; newer[71] = 'T';
        newer[63] = static_cast<char>(storage::kSchemaVersion + 1);
        CHECK(storage::peek_file_kind(write("newer.vault", newer)) == storage::FileKind::NewerVault);
        // Only 50 bytes of a real backup: too short.
        CHECK(storage::peek_file_kind(write("short.vault", backup_bytes.substr(0, 50))) ==
              storage::FileKind::NotSqlite);
    }

    // Locked: no backup.
    {
        VaultSession s;
        CHECK(s.make_backup(dir.file("x.vault"), 1).code() == ErrorCode::NotUnlocked);
    }

    return vault::test::result();
}
