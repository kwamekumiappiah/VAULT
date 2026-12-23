// Storage (M14): the vault file, in a temporary folder made and removed by this test.
// All data is synthetic.
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <sqlite3.h>  // only to build a version-1 file by hand

#include "check.h"
#include "core/init.h"
#include "core/record_format.h"
#include "core/storage.h"

namespace fs = std::filesystem;
using namespace vault::core;
using namespace vault::core::storage;

namespace {

// A fresh folder under the system's temp folder, with a random name; removed with everything in
// it when the test ends.
class TempDir {
public:
    TempDir() {
        const RecordId random = new_record_id();
        std::string name = "vault-test-";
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

std::vector<unsigned char> read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::vector<unsigned char>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

void write_file(const fs::path& path, const std::vector<unsigned char>& bytes) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

bool contains(const std::vector<unsigned char>& haystack, const std::string& needle) {
    return std::search(haystack.begin(), haystack.end(), needle.begin(), needle.end()) != haystack.end();
}

// Writes a big-endian 32-bit number into the SQLite file header (offset 60 = user_version,
// 68 = application_id), to make "other" SQLite files without needing SQLite in the test.
void patch_header(const fs::path& path, std::size_t offset, std::uint32_t value) {
    std::vector<unsigned char> bytes = read_file(path);
    CHECK(bytes.size() >= 100);
    if (bytes.size() < 100) {
        return;
    }
    bytes[offset] = static_cast<unsigned char>(value >> 24);
    bytes[offset + 1] = static_cast<unsigned char>(value >> 16);
    bytes[offset + 2] = static_cast<unsigned char>(value >> 8);
    bytes[offset + 3] = static_cast<unsigned char>(value);
    write_file(path, bytes);
}

Entry entry_named(const std::string& title) {
    Entry e;
    e.id = 1;
    e.title = title;
    e.username = "demo_user";
    e.url = "https://synthflix.example";
    e.created_at = 1700000000;
    e.updated_at = 1700000000;
    return e;
}

Bytes credential_body(const std::string& title, std::int64_t position = 0) {
    return record::encode_credential(entry_named(title), position).value_or(Bytes{});
}

bool same_header(const Header& a, const Header& b) {
    return a.format_version == b.format_version && a.kdf_algorithm == b.kdf_algorithm &&
           a.kdf_ops_limit == b.kdf_ops_limit && a.kdf_mem_limit == b.kdf_mem_limit && a.kdf_salt == b.kdf_salt &&
           a.wrapped_key == b.wrapped_key;
}

// The record with `id` among `records`, or null.
const StoredRecord* find(const std::vector<StoredRecord>& records, const RecordId& id) {
    for (const StoredRecord& record : records) {
        if (record.id == id) {
            return &record;
        }
    }
    return nullptr;
}

}  // namespace

int main() {
    CHECK(initialize());
    TempDir dir;
    CHECK(dir.created());

    // --- Record ids ---
    {
        std::set<RecordId> ids;
        bool any_zero = false;
        for (int i = 0; i < 1000; ++i) {
            const RecordId id = new_record_id();
            CHECK(id.size() == 16);
            any_zero = any_zero || id == RecordId{};
            ids.insert(id);
        }
        CHECK(ids.size() == 1000);  // all different
        CHECK(!any_zero);
    }

    const fs::path vault_path = dir.file("vault.db");
    const RecordId netflix_id = new_record_id();
    const RecordId category_id = new_record_id();
    const std::string password = "Velvet-Orbit-Lantern-Quill-47";

    // --- Create: schema, header, pragmas ---
    {
        Database db;
        CHECK(!db.is_open());
        CHECK(db.put_record(netflix_id, credential_body("x")).code() == ErrorCode::Invalid);  // not open

        const Status created = Database::create(vault_path, db);
        CHECK(created.ok());
        CHECK(db.is_open());
        CHECK(fs::exists(vault_path));

        Header header;
        CHECK(db.read_header(header).ok());
        CHECK(header.format_version == kFormatVersion);
        CHECK(!header.kdf_algorithm && !header.kdf_ops_limit && !header.kdf_mem_limit);
        CHECK(!header.kdf_salt && !header.wrapped_key);

        Pragmas pragmas;
        CHECK(db.read_pragmas(pragmas).ok());
        CHECK(pragmas.foreign_keys);
        CHECK(pragmas.secure_delete);
        CHECK(pragmas.temp_store == 2);  // MEMORY
        CHECK(pragmas.journal_mode == "delete");

        // Only random ids, opaque bodies and the header: no column could leak a title, a time,
        // a favourite flag or an order.
        std::vector<std::string> columns;
        CHECK(db.list_columns(columns).ok());
        const std::vector<std::string> expected = {
            "header.format_version",  "header.id",
            "header.kdf_algorithm",   "header.kdf_mem_limit",
            "header.kdf_ops_limit",   "header.kdf_salt",
            "header.wrapped_key",     "records.body",
            "records.id",             "recovery.id",
            "recovery.kdf_algorithm", "recovery.kdf_mem_limit",
            "recovery.kdf_ops_limit", "recovery.kdf_salt",
            "recovery.wrapped_key",   "secrets.body",
            "secrets.record_id",
        };
        CHECK(columns == expected);

        // A new vault has no recovery key.
        std::optional<RecoveryWrap> recovery;
        CHECK(db.read_recovery(recovery).ok());
        CHECK(!recovery.has_value());

        std::vector<StoredRecord> records;
        CHECK(db.load_records(records).ok());
        CHECK(records.empty());

        // A second create on the same path is refused and leaves the first file alone.
        Database second;
        CHECK(Database::create(vault_path, second).code() == ErrorCode::AlreadyExists);
        CHECK(!second.is_open());
    }
    CHECK(fs::exists(vault_path));

    // --- Put, close, reopen: everything persists ---
    {
        Database db;
        CHECK(Database::open(vault_path, db).ok());
        Category category;
        category.id = 3;
        category.name = "Personal";
        CHECK(db.put_record(netflix_id, credential_body("Synthflix")).ok());
        CHECK(db.put_record(category_id, record::encode_category(category, 0).value_or(Bytes{})).ok());
        const auto secret = record::encode_password(password);
        CHECK(secret.has_value());
        CHECK(db.put_secret(netflix_id, *secret).ok());
    }
    {
        Database db;
        CHECK(Database::open(vault_path, db).ok());
        std::vector<StoredRecord> records;
        CHECK(db.load_records(records).ok());
        CHECK(records.size() == 2);
        const StoredRecord* netflix = find(records, netflix_id);
        CHECK(netflix != nullptr);
        if (netflix != nullptr) {
            CHECK(netflix->body == credential_body("Synthflix"));
            const auto details = record::decode_credential(netflix->body);
            CHECK(details.has_value() && details->entry.title == "Synthflix");
        }
        const StoredRecord* personal = find(records, category_id);
        CHECK(personal != nullptr && record::kind_of(personal->body) == record::Kind::Category);

        SecretBytes secret;
        CHECK(db.get_secret(netflix_id, secret).ok());
        std::string read_back;
        CHECK(record::decode_password(secret, read_back));
        CHECK(read_back == password);
        wipe_secret(read_back);
        CHECK(db.get_secret(category_id, secret).code() == ErrorCode::NotFound);
        CHECK(secret.empty());

        // Replacing a record's body keeps its secret (an upsert, not delete + insert).
        CHECK(db.put_record(netflix_id, credential_body("Synthflix Premium")).ok());
        CHECK(db.load_records(records).ok());
        CHECK(records.size() == 2);
        CHECK(find(records, netflix_id) != nullptr && find(records, netflix_id)->body == credential_body("Synthflix Premium"));
        CHECK(db.get_secret(netflix_id, secret).ok());

        // Replacing a secret.
        CHECK(db.put_secret(netflix_id, record::encode_password("Another-Synthetic-Phrase-12").value()).ok());
        CHECK(db.get_secret(netflix_id, secret).ok());
        CHECK(record::decode_password(secret, read_back) && read_back == "Another-Synthetic-Phrase-12");
        wipe_secret(read_back);
    }

    // --- SQL injection text is just data ---
    {
        Database db;
        CHECK(Database::open(vault_path, db).ok());
        const std::string evil = "'); DROP TABLE records; --";
        const RecordId evil_id = new_record_id();
        // Inside an encoded body, and as the raw bytes of a body.
        CHECK(db.put_record(evil_id, credential_body(evil)).ok());
        const RecordId raw_id = new_record_id();
        const Bytes raw(evil.begin(), evil.end());
        CHECK(db.put_record(raw_id, raw).ok());
        CHECK(db.put_secret(raw_id, record::encode_password(evil).value()).ok());

        std::vector<StoredRecord> records;
        CHECK(db.load_records(records).ok());
        CHECK(records.size() == 4);  // nothing dropped
        const StoredRecord* back = find(records, evil_id);
        CHECK(back != nullptr);
        if (back != nullptr) {
            const auto decoded = record::decode_credential(back->body);
            CHECK(decoded.has_value() && decoded->entry.title == evil);
        }
        CHECK(find(records, raw_id) != nullptr && find(records, raw_id)->body == raw);
        SecretBytes secret;
        std::string read_back;
        CHECK(db.get_secret(raw_id, secret).ok());
        CHECK(record::decode_password(secret, read_back) && read_back == evil);
        std::vector<std::string> columns;
        CHECK(db.list_columns(columns).ok());
        CHECK(columns.size() == 17);  // every table still there
        CHECK(db.delete_record(evil_id).ok());
        CHECK(db.delete_record(raw_id).ok());
    }

    // --- Deleting: the secret goes with its record; secure_delete wipes the bytes ---
    {
        const RecordId marked_id = new_record_id();
        const std::string marker = "Velvet-Orbit-Marker-Quill-99";
        {
            Database db;
            CHECK(Database::open(vault_path, db).ok());
            CHECK(db.put_record(marked_id, credential_body(marker)).ok());
            CHECK(db.put_secret(marked_id, record::encode_password(marker + "-secret").value()).ok());
        }
        // M14 stores bodies unencrypted, so the marker is in the file now (M16 encrypts them).
        CHECK(contains(read_file(vault_path), marker));
        {
            Database db;
            CHECK(Database::open(vault_path, db).ok());
            CHECK(db.delete_record(marked_id).ok());
            SecretBytes secret;
            CHECK(db.get_secret(marked_id, secret).code() == ErrorCode::NotFound);  // cascaded
            CHECK(db.delete_record(marked_id).code() == ErrorCode::NotFound);
            CHECK(db.delete_secret(marked_id).code() == ErrorCode::NotFound);
        }
        // secure_delete overwrote the deleted rows: the bytes are gone from the file, not just
        // marked as free space.
        CHECK(!contains(read_file(vault_path), marker));
        CHECK(!fs::exists(dir.file("vault.db-journal")));  // journal_mode=DELETE leaves no journal
    }

    // --- Secrets need a record; bad sizes are refused ---
    {
        Database db;
        CHECK(Database::open(vault_path, db).ok());
        const auto secret = record::encode_password(password);
        CHECK(db.put_secret(new_record_id(), *secret).code() == ErrorCode::NotFound);
        CHECK(db.delete_secret(netflix_id).ok());
        SecretBytes none;
        CHECK(db.get_secret(netflix_id, none).code() == ErrorCode::NotFound);
        CHECK(db.put_secret(netflix_id, *secret).ok());

        CHECK(db.put_record(new_record_id(), Bytes{}).code() == ErrorCode::Invalid);
        CHECK(db.put_record(new_record_id(), Bytes(kMaxBlobSize + 1, 1)).code() == ErrorCode::TooLarge);
        CHECK(db.put_secret(netflix_id, SecretBytes()).code() == ErrorCode::Invalid);
        CHECK(db.put_secret(netflix_id, SecretBytes(kMaxBlobSize + 1)).code() == ErrorCode::TooLarge);
        const RecordId largest_id = new_record_id();
        CHECK(db.put_record(largest_id, Bytes(kMaxBlobSize, 7)).ok());
        CHECK(db.delete_record(largest_id).ok());
    }

    // --- Transactions ---
    {
        Database db;
        CHECK(Database::open(vault_path, db).ok());
        std::vector<StoredRecord> before;
        CHECK(db.load_records(before).ok());

        const RecordId dropped = new_record_id();
        {
            Transaction transaction;
            CHECK(Transaction::begin(db, transaction).ok());
            CHECK(transaction.active());
            CHECK(db.put_record(dropped, credential_body("Never saved")).ok());
            CHECK(db.delete_record(netflix_id).ok());
            // No commit: leaving the block rolls everything back.
        }
        std::vector<StoredRecord> after;
        CHECK(db.load_records(after).ok());
        CHECK(after.size() == before.size());
        CHECK(find(after, dropped) == nullptr);
        CHECK(find(after, netflix_id) != nullptr);
        SecretBytes secret;
        CHECK(db.get_secret(netflix_id, secret).ok());  // the cascade was rolled back too

        Transaction explicit_rollback;
        CHECK(Transaction::begin(db, explicit_rollback).ok());
        CHECK(db.put_record(dropped, credential_body("Never saved")).ok());
        explicit_rollback.rollback();
        CHECK(!explicit_rollback.active());
        CHECK(db.load_records(after).ok() && find(after, dropped) == nullptr);

        const RecordId kept = new_record_id();
        Transaction transaction;
        CHECK(Transaction::begin(db, transaction).ok());
        Transaction nested;
        CHECK(!Transaction::begin(db, nested).ok());  // one at a time
        CHECK(db.put_record(kept, credential_body("Saved together")).ok());
        CHECK(db.put_secret(kept, record::encode_password(password).value()).ok());
        CHECK(transaction.commit().ok());
        CHECK(!transaction.active());
        CHECK(transaction.commit().code() == ErrorCode::Invalid);  // nothing left to commit
        CHECK(db.load_records(after).ok() && find(after, kept) != nullptr);
        CHECK(db.delete_record(kept).ok());

        Transaction closed;
        Database not_open;
        CHECK(Transaction::begin(not_open, closed).code() == ErrorCode::Invalid);
    }

    // --- Header (M15's columns) ---
    {
        Header header;
        header.kdf_algorithm = 2;
        header.kdf_ops_limit = 3;
        header.kdf_mem_limit = 268435456;
        header.kdf_salt = Bytes(16, 0xA5);
        header.wrapped_key = Bytes(72, 0x5A);
        {
            Database db;
            CHECK(Database::open(vault_path, db).ok());
            CHECK(db.write_header(header).ok());
            Header bad = header;
            bad.format_version = kFormatVersion + 1;
            CHECK(db.write_header(bad).code() == ErrorCode::Invalid);
            bad = header;
            bad.kdf_salt = Bytes(kMaxHeaderBlobSize + 1, 1);
            CHECK(db.write_header(bad).code() == ErrorCode::TooLarge);
            Header empty_salt = header;
            empty_salt.kdf_salt = Bytes{};  // empty, but present (not NULL)
            CHECK(db.write_header(empty_salt).ok());
            Header read_back;
            CHECK(db.read_header(read_back).ok());
            CHECK(read_back.kdf_salt.has_value() && read_back.kdf_salt->empty());
            CHECK(db.write_header(header).ok());
        }
        Database db;
        CHECK(Database::open(vault_path, db).ok());
        Header read_back;
        CHECK(db.read_header(read_back).ok());
        CHECK(same_header(read_back, header));

        // Back to M14's empty header.
        CHECK(db.write_header(Header{}).ok());
        CHECK(db.read_header(read_back).ok());
        CHECK(same_header(read_back, Header{}));
    }

    // --- Recovery row (R6) ---
    {
        RecoveryWrap recovery;
        recovery.kdf_algorithm = 2;
        recovery.kdf_ops_limit = 3;
        recovery.kdf_mem_limit = 268435456;
        recovery.kdf_salt = Bytes(16, 0x3C);
        recovery.wrapped_key = Bytes(73, 0xC3);
        {
            Database db;
            CHECK(Database::open(vault_path, db).ok());
            CHECK(db.write_recovery(recovery).ok());
            // Writing again replaces it: there is only ever one row.
            RecoveryWrap other = recovery;
            other.kdf_salt = Bytes(16, 0x11);
            CHECK(db.write_recovery(other).ok());
            CHECK(db.write_recovery(recovery).ok());

            RecoveryWrap bad = recovery;
            bad.kdf_salt.clear();
            CHECK(db.write_recovery(bad).code() == ErrorCode::Invalid);
            bad = recovery;
            bad.wrapped_key = Bytes(kMaxHeaderBlobSize + 1, 1);
            CHECK(db.write_recovery(bad).code() == ErrorCode::TooLarge);
        }
        {
            Database db;
            CHECK(Database::open(vault_path, db).ok());
            std::optional<RecoveryWrap> read_back;
            CHECK(db.read_recovery(read_back).ok());
            CHECK(read_back.has_value());
            if (read_back) {
                CHECK(read_back->kdf_algorithm == 2 && read_back->kdf_ops_limit == 3);
                CHECK(read_back->kdf_mem_limit == 268435456);
                CHECK(read_back->kdf_salt == recovery.kdf_salt);
                CHECK(read_back->wrapped_key == recovery.wrapped_key);
            }
            // The header is a different row: untouched.
            Header header;
            CHECK(db.read_header(header).ok());
            CHECK(same_header(header, Header{}));

            CHECK(db.delete_recovery().ok());
            CHECK(db.read_recovery(read_back).ok() && !read_back.has_value());
            CHECK(db.delete_recovery().ok());  // none there: still fine
        }
    }

    // --- A version-1 file (M14 / M16, before R6) is upgraded when opened ---
    {
        const fs::path old_path = dir.file("version1.db");
        const RecordId old_id = new_record_id();
        {
            // Build it the way VAULT 1 did: its three tables, word for word, and user_version 1.
            sqlite3* raw = nullptr;
            CHECK(sqlite3_open_v2(old_path.u8string().c_str(), &raw, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE,
                                  nullptr) == SQLITE_OK);
            const char* script =
                "CREATE TABLE header (id INTEGER PRIMARY KEY CHECK (id = 1), format_version INTEGER NOT NULL, "
                "kdf_algorithm INTEGER, kdf_ops_limit INTEGER, kdf_mem_limit INTEGER, kdf_salt BLOB, wrapped_key BLOB) "
                "STRICT;"
                "CREATE TABLE records (id BLOB NOT NULL PRIMARY KEY CHECK (length(id) = 16), body BLOB NOT NULL) "
                "STRICT, WITHOUT ROWID;"
                "CREATE TABLE secrets (record_id BLOB NOT NULL PRIMARY KEY REFERENCES records (id) ON DELETE CASCADE, "
                "body BLOB NOT NULL) STRICT, WITHOUT ROWID;"
                "PRAGMA application_id = 1447119956;"
                "PRAGMA user_version = 1;"
                "INSERT INTO header (id, format_version) VALUES (1, 1);";
            CHECK(sqlite3_exec(raw, script, nullptr, nullptr, nullptr) == SQLITE_OK);
            sqlite3_stmt* insert = nullptr;
            CHECK(sqlite3_prepare_v2(raw, "INSERT INTO records (id, body) VALUES (?1, ?2)", -1, &insert, nullptr) ==
                  SQLITE_OK);
            const Bytes body = credential_body("Old Synthflix");
            sqlite3_bind_blob(insert, 1, old_id.data(), static_cast<int>(old_id.size()), SQLITE_TRANSIENT);
            sqlite3_bind_blob(insert, 2, body.data(), static_cast<int>(body.size()), SQLITE_TRANSIENT);
            CHECK(sqlite3_step(insert) == SQLITE_DONE);
            sqlite3_finalize(insert);
            sqlite3_close_v2(raw);
        }
        {
            Database db;
            CHECK(Database::open(old_path, db).ok());
            std::vector<std::string> columns;
            CHECK(db.list_columns(columns).ok());
            CHECK(columns.size() == 17);  // the recovery table is there now
            std::optional<RecoveryWrap> recovery;
            CHECK(db.read_recovery(recovery).ok() && !recovery.has_value());
            std::vector<StoredRecord> records;
            CHECK(db.load_records(records).ok());
            CHECK(records.size() == 1 && find(records, old_id) != nullptr);  // data kept
        }
        // Stored for good: the file now says version 2 (SQLite header offset 60, big-endian).
        const std::vector<unsigned char> bytes = read_file(old_path);
        CHECK(bytes.size() >= 100 && bytes[60] == 0 && bytes[61] == 0 && bytes[62] == 0 &&
              bytes[63] == static_cast<unsigned char>(kSchemaVersion));
        Database again;
        CHECK(Database::open(old_path, again).ok());  // and opens normally the second time

        // A version-1 file with an extra table is refused, not upgraded.
        const fs::path odd_path = dir.file("version1-odd.db");
        {
            sqlite3* raw = nullptr;
            CHECK(sqlite3_open_v2(odd_path.u8string().c_str(), &raw, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE,
                                  nullptr) == SQLITE_OK);
            CHECK(sqlite3_exec(raw,
                               "CREATE TABLE header (id INTEGER PRIMARY KEY CHECK (id = 1), format_version INTEGER "
                               "NOT NULL, kdf_algorithm INTEGER, kdf_ops_limit INTEGER, kdf_mem_limit INTEGER, "
                               "kdf_salt BLOB, wrapped_key BLOB) STRICT;"
                               "CREATE TABLE records (id BLOB NOT NULL PRIMARY KEY CHECK (length(id) = 16), body "
                               "BLOB NOT NULL) STRICT, WITHOUT ROWID;"
                               "CREATE TABLE secrets (record_id BLOB NOT NULL PRIMARY KEY REFERENCES records (id) "
                               "ON DELETE CASCADE, body BLOB NOT NULL) STRICT, WITHOUT ROWID;"
                               "CREATE TABLE extra (x INTEGER);"
                               "PRAGMA application_id = 1447119956;"
                               "PRAGMA user_version = 1;"
                               "INSERT INTO header (id, format_version) VALUES (1, 1);",
                               nullptr, nullptr, nullptr) == SQLITE_OK);
            sqlite3_close_v2(raw);
        }
        Database odd;
        CHECK(Database::open(odd_path, odd).code() == ErrorCode::Corrupt);
        const std::vector<unsigned char> odd_bytes = read_file(odd_path);
        CHECK(odd_bytes.size() >= 100 && odd_bytes[63] == 1);  // left as version 1
    }

    // --- Moving a Database ---
    {
        Database first;
        CHECK(Database::open(vault_path, first).ok());
        Database second = std::move(first);
        CHECK(!first.is_open());  // NOLINT: checking the moved-from state on purpose
        CHECK(second.is_open());
        std::vector<StoredRecord> records;
        CHECK(second.load_records(records).ok());
        CHECK(first.load_records(records).code() == ErrorCode::Invalid);
        second.close();
        CHECK(!second.is_open());
    }

    // --- Files that are not (this) VAULT's are refused ---
    {
        Database db;
        CHECK(Database::open(dir.file("missing.db"), db).code() == ErrorCode::CantOpen);
        CHECK(Database::open(dir.file(""), db).code() == ErrorCode::CantOpen);  // the folder itself

        // Random bytes: not a SQLite file. And it is left exactly as it was.
        std::vector<unsigned char> noise(8192);
        const RecordId seed = new_record_id();
        for (std::size_t i = 0; i < noise.size(); ++i) {
            noise[i] = static_cast<unsigned char>(seed[i % seed.size()] ^ (i * 131));
        }
        write_file(dir.file("garbage.db"), noise);
        CHECK(Database::open(dir.file("garbage.db"), db).code() == ErrorCode::NotAVault);
        CHECK(!db.is_open());
        CHECK(read_file(dir.file("garbage.db")) == noise);

        // A text file and an empty file.
        const std::string text = "Synthflix demo_user Velvet-Orbit-Lantern-Quill-47\n";
        write_file(dir.file("notes.txt"), std::vector<unsigned char>(text.begin(), text.end()));
        CHECK(Database::open(dir.file("notes.txt"), db).code() == ErrorCode::NotAVault);
        write_file(dir.file("empty.db"), {});
        CHECK(Database::open(dir.file("empty.db"), db).code() == ErrorCode::NotAVault);
        CHECK(read_file(dir.file("empty.db")).empty());

        // A real SQLite file from another program (application_id 0): refused and untouched.
        const fs::path other = dir.file("other.db");
        fs::copy_file(vault_path, other);
        patch_header(other, 68, 0);
        const std::vector<unsigned char> other_bytes = read_file(other);
        CHECK(Database::open(other, db).code() == ErrorCode::NotAVault);
        CHECK(read_file(other) == other_bytes);

        // A VAULT file from a newer VAULT (user_version 2).
        const fs::path newer = dir.file("newer.db");
        fs::copy_file(vault_path, newer);
        patch_header(newer, 60, static_cast<std::uint32_t>(kSchemaVersion + 1));
        CHECK(Database::open(newer, db).code() == ErrorCode::NewerVersion);

        // A VAULT id with no layout version: half-made or damaged.
        const fs::path unversioned = dir.file("unversioned.db");
        fs::copy_file(vault_path, unversioned);
        patch_header(unversioned, 60, 0);
        CHECK(Database::open(unversioned, db).code() == ErrorCode::Corrupt);

        // Garbage in the middle of a real vault file (the records' page): refused, not misread.
        const fs::path damaged = dir.file("damaged.db");
        fs::copy_file(vault_path, damaged);
        std::vector<unsigned char> bytes = read_file(damaged);
        CHECK(bytes.size() >= 4096 * 2);
        for (std::size_t i = 4096 + 8; i < bytes.size() && i < 4096 * 3; ++i) {
            bytes[i] = static_cast<unsigned char>(0xA5 ^ i);
        }
        write_file(damaged, bytes);
        const Status damaged_status = Database::open(damaged, db);
        CHECK(!damaged_status.ok());
        CHECK(!db.is_open());

        // Error messages never contain vault data.
        CHECK(damaged_status.message().find("Synthflix") == std::string::npos);
        CHECK(!damaged_status.message().empty());

        // The original is still fine after all that.
        CHECK(Database::open(vault_path, db).ok());
    }

    return vault::test::result();
}
