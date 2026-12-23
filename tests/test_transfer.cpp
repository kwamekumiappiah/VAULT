// Import and export (B2): core::transfer (reading other managers' CSV files, VAULT's own CSV)
// and VaultSession::import_items / undo_import / export_csv on a real, encrypted vault in a
// temporary folder made and removed by this test. All data and passwords are synthetic.
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "check.h"
#include "core/crypto.h"
#include "core/init.h"
#include "core/storage.h"
#include "core/transfer.h"
#include "core/vault_session.h"

namespace fs = std::filesystem;
using namespace vault::core;
using transfer::ReadError;
using transfer::Source;

namespace {

const std::string kMaster = "Synthetic-Meadow-Copper-Kite-41";
constexpr std::int64_t kNow = 1'800'000'000;

const transfer::ImportedItem* item_titled(const transfer::ImportFile& file, const std::string& title) {
    for (const transfer::ImportedItem& item : file.items) {
        if (item.details.title == title) {
            return &item;
        }
    }
    return nullptr;
}

std::string read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

fs::path temp_folder() {
    const storage::RecordId random = storage::new_record_id();
    std::string name = "vault-transfer-test-";
    for (const unsigned char byte : random) {
        name += "0123456789abcdef"[byte >> 4];
        name += "0123456789abcdef"[byte & 0x0F];
    }
    return fs::temp_directory_path() / name;
}

}  // namespace

int main() {
    CHECK(initialize());
    transfer::ImportFile file;

    // --- Chrome (and Edge, Brave): name,url,username,password,note ---
    CHECK(transfer::read_import("name,url,username,password,note\r\n"
                                "Demo Mail,https://mail.demo.example.com/login,demo_user,synthetic-pw-1,\r\n"
                                ",https://www.shop.example.com,shopper,synthetic-pw-2,a note\r\n",
                                kNow, file) == ReadError::None);
    CHECK(file.source == Source::Chrome && file.items.size() == 2 && file.problems.empty());
    CHECK(file.items[0].details.title == "Demo Mail" && file.items[0].password == "synthetic-pw-1");
    CHECK(file.items[0].details.username == "demo_user" && file.items[0].details.has_password);
    CHECK(file.items[0].details.created_at == kNow && file.items[0].details.password_changed_at == kNow);
    CHECK(file.items[1].details.title == "shop.example.com");  // no name: the website's
    CHECK(file.items[1].details.notes == "a note");

    // --- Firefox: no title column; times in milliseconds ---
    CHECK(transfer::read_import("\"url\",\"username\",\"password\",\"httpRealm\",\"formActionOrigin\",\"guid\","
                                "\"timeCreated\",\"timeLastUsed\",\"timePasswordChanged\"\n"
                                "\"https://forum.example.org\",\"fox\",\"synthetic-pw-3\",,\"\",\"{x}\","
                                "\"1700000000000\",\"1700000001000\",\"1750000000000\"\n",
                                kNow, file) == ReadError::None);
    CHECK(file.source == Source::Firefox && file.items.size() == 1);
    CHECK(file.items[0].details.title == "forum.example.org");
    CHECK(file.items[0].details.created_at == 1'700'000'000 && file.items[0].details.password_changed_at == 1'750'000'000);

    // --- Bitwarden: folders, favourites, several websites, TOTP, cards skipped, notes kept ---
    CHECK(transfer::read_import(
              "folder,favorite,type,name,notes,fields,reprompt,login_uri,login_username,login_password,login_totp\n"
              "Work,1,login,Demo Git,,,0,\"https://git.example.com,https://ci.example.com\",dev,synthetic-pw-4,"
              "JBSWY3DPEHPK3PXP\n"
              ",,card,Demo Card,,,0,,,,\n"
              "Personal,,note,Demo Note,remember the milk,,0,,,,\n",
              kNow, file) == ReadError::None);
    CHECK(file.source == Source::Bitwarden && file.items.size() == 2 && file.not_logins == 1);
    const transfer::ImportedItem* git = item_titled(file, "Demo Git");
    CHECK(git != nullptr && git->folder == "Work" && git->details.favorite);
    CHECK(git != nullptr && git->details.url == "https://git.example.com");
    CHECK(git != nullptr && git->details.notes.find("Other websites: https://ci.example.com") != std::string::npos);
    CHECK(git != nullptr && git->details.notes.find("JBSWY3DPEHPK3PXP") != std::string::npos);
    const transfer::ImportedItem* note = item_titled(file, "Demo Note");
    CHECK(note != nullptr && note->password.empty() && !note->details.has_password);
    CHECK(note != nullptr && note->details.notes == "remember the milk" && note->folder == "Personal");

    // --- LastPass: grouping (nested), fav, secure notes (http://sn) ---
    CHECK(transfer::read_import("url,username,password,totp,extra,name,grouping,fav\n"
                                "https://bank.example.com,saver,synthetic-pw-5,,,Demo Bank,Finance\\Banks,1\n"
                                "http://sn,,,,wifi code: synthetic,Demo Wifi,,0\n",
                                kNow, file) == ReadError::None);
    CHECK(file.source == Source::LastPass && file.items.size() == 2);
    CHECK(item_titled(file, "Demo Bank") != nullptr && item_titled(file, "Demo Bank")->folder == "Banks");
    CHECK(item_titled(file, "Demo Wifi") != nullptr && item_titled(file, "Demo Wifi")->details.url.empty());

    // --- KeePassXC: groups under Root ---
    CHECK(transfer::read_import("\"Group\",\"Title\",\"Username\",\"Password\",\"URL\",\"Notes\",\"TOTP\",\"Icon\","
                                "\"Last Modified\",\"Created\"\n"
                                "\"Root\",\"Demo Router\",\"admin\",\"synthetic-pw-6\",\"\",\"\",\"\",\"0\",\"\",\"\"\n"
                                "\"Root/Games\",\"Demo Game\",\"player\",\"synthetic-pw-7\",\"\",\"\",\"\",\"0\",\"\",\"\"\n",
                                kNow, file) == ReadError::None);
    CHECK(file.source == Source::KeePassXC && file.items.size() == 2);
    CHECK(item_titled(file, "Demo Router")->folder.empty() && item_titled(file, "Demo Game")->folder == "Games");

    // --- KeePass, 1Password, Proton Pass: recognised by their columns ---
    CHECK(transfer::read_import("\"Account\",\"Login Name\",\"Password\",\"Web Site\",\"Comments\"\n"
                                "\"Demo\",\"kp\",\"synthetic-pw-8\",\"https://kp.example.com\",\"\"\n",
                                kNow, file) == ReadError::None);
    CHECK(file.source == Source::KeePass && file.items.size() == 1 && file.items[0].details.username == "kp");
    CHECK(transfer::read_import("Title,Url,Username,Password,OTPAuth,Favorite,Archived,Tags,Notes\n"
                                "Demo One,https://one.example.com,op,synthetic-pw-9,,true,false,\"home; shared\",\n",
                                kNow, file) == ReadError::None);
    CHECK(file.source == Source::OnePassword && file.items.size() == 1 && file.items[0].details.favorite);
    CHECK(file.items[0].details.tags == std::vector<std::string>({"home", "shared"}));
    CHECK(transfer::read_import("type,name,url,email,username,password,note,totp,createTime,modifyTime,vault\n"
                                "login,Demo Proton,https://p.example.com,demo@example.com,,synthetic-pw-10,,,"
                                "1600000000,1600000000,Personal\n",
                                kNow, file) == ReadError::None);
    CHECK(file.source == Source::ProtonPass && file.items.size() == 1);
    CHECK(file.items[0].details.username == "demo@example.com" && file.items[0].folder == "Personal");
    CHECK(file.items[0].details.created_at == 1'600'000'000);

    // --- Problems: listed with the reason, never with the value ---
    const std::string long_password(300, 'p');
    CHECK(transfer::read_import("name,url,username,password\n"
                                "Too Long,https://x.example.com,u," + long_password + "\n"
                                ",,,\n"
                                "Fine,https://ok.example.com,u,synthetic-pw-11\n",
                                kNow, file) == ReadError::None);
    CHECK(file.items.size() == 1 && file.problems.size() == 2);
    CHECK(file.problems[0].line == 2 && file.problems[0].reason.find("password") != std::string::npos);
    CHECK(file.problems[0].reason.find(long_password) == std::string::npos);
    CHECK(file.problems[1].line == 3 && file.problems[1].reason == "it is empty");
    // A long title is shortened instead (it's only a label).
    CHECK(transfer::read_import("name,url,username,password\n" + std::string(100, 'T') + ",,,synthetic\n", kNow, file) ==
          ReadError::None);
    CHECK(file.items.size() == 1 && file.items[0].details.title == std::string(64, 'T'));

    // --- Files that can't be read ---
    CHECK(transfer::read_import("hello,world\n1,2\n", kNow, file) == ReadError::NoColumns);  // no password column
    CHECK(transfer::read_import("name,password\n", kNow, file) == ReadError::Empty);
    CHECK(transfer::read_import("", kNow, file) == ReadError::NoColumns);
    CHECK(transfer::read_import("name,password\n\"open,x\n", kNow, file) == ReadError::BadCsv && file.line == 2);
    CHECK(transfer::read_import(std::string("PK\x03\x04\0\0binary", 12), kNow, file) == ReadError::NotText);
    CHECK(transfer::read_import("name,password\n\xFF\xFE,x\n", kNow, file) == ReadError::NotText);
    CHECK(transfer::read_import(std::string(transfer::kMaxImportBytes + 1, 'x'), kNow, file) == ReadError::TooLarge);

    // --- Duplicates: same website and username (case ignored), or same title without a website ---
    {
        CHECK(transfer::read_import("name,url,username,password\n"
                                    "A,https://www.Mail.Example.com/x,Demo_User,p1\n"
                                    "B,https://mail.example.com,other,p2\n"
                                    "Note,,demo,p3\n"
                                    "Again,https://mail.example.com,other,p4\n",
                                    kNow, file) == ReadError::None);
        Entry existing;
        existing.title = "Mail";
        existing.url = "https://mail.example.com";
        existing.username = "demo_user";
        Entry note_entry;
        note_entry.title = "note";
        note_entry.username = "Demo";
        CHECK(transfer::mark_duplicates(file.items, {existing, note_entry}) == 3);
        CHECK(file.items[0].duplicate && !file.items[1].duplicate && file.items[2].duplicate && file.items[3].duplicate);
    }

    // --- Export lines ---
    {
        Entry e;
        e.title = "Demo, Inc";
        e.url = "https://demo.example.com";
        e.username = "demo";
        e.notes = "two\nlines";
        e.tags = {"work", "shared"};
        e.favorite = true;
        CHECK(transfer::export_header() == "name,url,username,password,note,folder,tags,favorite\r\n");
        CHECK(transfer::export_row(e, "synthetic,\"pw\"", "Work") ==
              "\"Demo, Inc\",https://demo.example.com,demo,\"synthetic,\"\"pw\"\"\",\"two\nlines\",Work,work; shared,1\r\n");
    }

    // --- The session: import, Undo, export, and reading VAULT's own export back ---
    const fs::path dir = temp_folder();
    CHECK(fs::create_directory(dir));
    {
        const fs::path vault = dir / "vault.db";
        VaultSession s;
        CHECK(s.create(vault, kMaster, crypto::minimum_kdf_cost(), Settings{}, {}).ok());
        Category work;
        work.id = s.next_category_id();
        work.name = "WORK";  // an existing category: "Work" from the file goes in here
        work.icon = "folder";
        CHECK(s.save_category(work).ok());

        CHECK(transfer::read_import(
                  "folder,favorite,type,name,notes,fields,reprompt,login_uri,login_username,login_password,login_totp\n"
                  "Work,1,login,Demo Git,,,0,https://git.example.com,dev,synthetic-pw-12,\n"
                  "Games,,login,Demo Game,,,0,https://game.example.com,player,synthetic-pw-13,\n"
                  ",,note,Demo Note,remember,,0,,,,\n",
                  kNow, file) == ReadError::None);
        VaultSession::ImportResult imported;
        CHECK(s.import_items(file.items, kNow, imported).ok());
        CHECK(imported.credential_ids.size() == 3 && imported.category_ids.size() == 1);  // "Games" is new
        CHECK(s.data().entries.size() == 3 && s.data().categories.size() == 2);
        const Entry* gitEntry = s.find_credential(imported.credential_ids[0]);
        CHECK(gitEntry != nullptr && gitEntry->category_id == work.id && gitEntry->favorite && gitEntry->has_password);
        SecretBytes password;
        CHECK(s.password_of(imported.credential_ids[1], password).ok());
        CHECK(std::string(reinterpret_cast<const char*>(password.data()), password.size()) == "synthetic-pw-13");
        CHECK(!s.find_credential(imported.credential_ids[2])->has_password);
        transfer::wipe_items(file.items);
        CHECK(file.items.empty());

        // Saved for real: still there after locking and unlocking.
        s.lock();
        CHECK(s.unlock(vault, kMaster).ok() && s.data().entries.size() == 3);

        // Export: needs the master password; writes everything, readable by VAULT again.
        const fs::path csv = dir / "export.csv";
        std::size_t exported = 0;
        CHECK(s.export_csv(csv, "wrong-synthetic-password", exported).code() == session::ErrorCode::WrongPasswordOrDamaged);
        CHECK(!fs::exists(csv) && exported == 0);
        CHECK(s.export_csv(vault, kMaster, exported).code() == session::ErrorCode::Invalid);  // never over the vault
        CHECK(s.export_csv(csv, kMaster, exported).ok() && exported == 3);
        CHECK(fs::exists(csv) && !fs::exists(dir / "export.csv.part"));
        transfer::ImportFile back;
        CHECK(transfer::read_import(read_file(csv), kNow, back) == ReadError::None);
        CHECK(back.source == Source::Vault && back.items.size() == 3);
        CHECK(item_titled(back, "Demo Game") != nullptr && item_titled(back, "Demo Game")->password == "synthetic-pw-13");
        CHECK(item_titled(back, "Demo Game")->folder == "Games");
        CHECK(item_titled(back, "Demo Git")->folder == "WORK" && item_titled(back, "Demo Git")->details.favorite);
        // Importing it again: everything is a duplicate.
        CHECK(transfer::mark_duplicates(back.items, s.data().entries) == 3);
        transfer::wipe_items(back.items);

        // Undo: the imported credentials go, and "Games" (now empty); "WORK" was there before.
        CHECK(s.undo_import(imported).ok());
        CHECK(s.data().entries.empty() && s.data().categories.size() == 1 && s.data().categories[0].name == "WORK");
        CHECK(s.undo_import(imported).ok());  // twice: nothing left to do
        s.lock();
        CHECK(s.import_items({}, kNow, imported).code() == session::ErrorCode::NotUnlocked);
    }
    std::error_code ignored;
    fs::remove_all(dir, ignored);
    return vault::test::result();
}
