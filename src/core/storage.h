#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "core/secret_bytes.h"

// SQLite's own types, declared here without including sqlite3.h, so code that uses storage (later
// the UI) never sees SQLite itself.
struct sqlite3;
struct sqlite3_stmt;

// The vault file (M14): a SQLite database that stores opaque record bodies (record_format.h).
//
// What the file holds, and nothing else (see docs/search-design.md, "What the database stores"):
//
//   header   exactly one row: the vault format version, plus columns kept for M15 (key-derivation
//            settings, salt, wrapped vault key), empty (NULL) in M14
//   records  id  16 random bytes (never a counter, so ids say nothing about order or count)
//            body  the padded record body; its kind, fields, timestamps, favourite flag, order
//                  and category link are all inside (and from M16 encrypted)
//   secrets  record_id  the credential record it belongs to (deleted with it)
//            body  that credential's password body, apart from its details, so the list and
//                  search never need to decrypt a password
//   recovery at most one row (R6): the vault key wrapped a second time, under the recovery code,
//            with that wrap's own key-derivation settings and salt. No row = no recovery key.
//
// Layout versions (PRAGMA user_version): 1 = M14's three tables; 2 = R6, adds `recovery`. A
// version-1 file is upgraded to 2 when it is opened (one transaction: the new, empty table and
// the new number), so older files keep working.
//
// Every SQL statement is a fixed string in storage.cpp; values only ever go in through
// sqlite3_bind_*. Error messages are fixed texts plus SQLite's generic description of its error
// code: never a record's contents.
namespace vault::core::storage {

inline constexpr std::size_t kRecordIdSize = 16;
using RecordId = std::array<unsigned char, kRecordIdSize>;
using Bytes = std::vector<unsigned char>;

// "VALT" in ASCII, written into the SQLite file header (PRAGMA application_id). A SQLite file
// without it is not a VAULT file and is refused.
inline constexpr std::int32_t kApplicationId = 0x56414C54;
// The table layout version (PRAGMA user_version). A file with a higher number was written by a
// newer VAULT and is refused rather than misread.
inline constexpr std::int32_t kSchemaVersion = 2;
// The oldest layout open() still accepts (and upgrades).
inline constexpr std::int32_t kOldestSchemaVersion = 1;
// The vault format version stored in the header row (what the bodies mean: M14 = 1). A higher
// one is refused the same way.
inline constexpr std::int64_t kFormatVersion = 1;

// The largest blob (record or secret body) storage writes or reads. A padded body is at most
// record::kMaxBodySize (64 KiB); this leaves room for M15's encryption overhead without letting a
// damaged file make VAULT read absurd amounts.
inline constexpr std::size_t kMaxBlobSize = 256 * 1024;
// The largest header blob (salt, wrapped key): those are a few dozen bytes.
inline constexpr std::size_t kMaxHeaderBlobSize = 1024;

enum class ErrorCode {
    None,
    CantOpen,       // the file doesn't exist, can't be opened, or is a link
    AlreadyExists,  // create(): something is already at that path
    NotAVault,      // not a SQLite file, or a SQLite file that isn't a VAULT
    NewerVersion,   // written by a newer VAULT (schema or format version too high)
    Corrupt,        // a VAULT file whose contents are damaged or don't match the layout
    Busy,           // another program has the file locked
    NotFound,       // no record/secret with that id
    TooLarge,       // a blob over kMaxBlobSize / kMaxHeaderBlobSize
    Invalid,        // a bad argument (e.g. an empty body)
    Failed,         // any other SQLite failure (disk full, I/O error, ...)
};

// The outcome of an operation: ok, or an error code with a message for logs and developers.
// The message never contains data from the vault.
class [[nodiscard]] Status {
public:
    Status() = default;  // ok
    Status(ErrorCode code, std::string message) : code_(code), message_(std::move(message)) {}

    [[nodiscard]] bool ok() const { return code_ == ErrorCode::None; }
    [[nodiscard]] ErrorCode code() const { return code_; }
    [[nodiscard]] const std::string& message() const { return message_; }

private:
    ErrorCode code_ = ErrorCode::None;
    std::string message_;
};

// 16 random bytes from libsodium (randombytes_buf). Call vault::core::initialize() first.
[[nodiscard]] RecordId new_record_id();

// What a file is, judged only from the first 100 bytes (the SQLite file header): a quick check
// before restoring, so a wrong file is reported at once. It only reads, never opens the file as
// a database, so the file can't be changed. A file that passes can still be damaged further in:
// restoring checks it fully.
enum class FileKind {
    Missing,     // nothing there, not a regular file, or it can't be read
    NotSqlite,   // not a SQLite database at all (a photo, a text file, ...)
    NotVault,    // a SQLite database, but not one VAULT made (no "VALT" application id)
    NewerVault,  // a VAULT file from a newer VAULT (schema version too high)
    Vault,       // looks like a VAULT file
};
[[nodiscard]] FileKind peek_file_kind(const std::filesystem::path& path);

struct StoredRecord {
    RecordId id{};
    Bytes body;
};

// The header row. Everything but the format version is for M15 and empty in M14.
struct Header {
    std::int64_t format_version = kFormatVersion;
    std::optional<std::int64_t> kdf_algorithm;  // which key-derivation function (Argon2id)
    std::optional<std::int64_t> kdf_ops_limit;  // its time cost
    std::optional<std::int64_t> kdf_mem_limit;  // its memory cost, in bytes
    std::optional<Bytes> kdf_salt;
    std::optional<Bytes> wrapped_key;           // the vault key, encrypted with the derived key
};

// The recovery row (R6): the vault key wrapped under the recovery code, and how that code's key
// is derived. Every field is required; a recovery key is either there completely or not at all.
struct RecoveryWrap {
    std::int64_t kdf_algorithm = 0;
    std::int64_t kdf_ops_limit = 0;
    std::int64_t kdf_mem_limit = 0;
    Bytes kdf_salt;
    Bytes wrapped_key;
};

// What the connection's safety settings really are (read back from SQLite), for checks and tests.
struct Pragmas {
    bool foreign_keys = false;
    bool secure_delete = false;
    std::int64_t temp_store = 0;  // 2 = MEMORY
    std::string journal_mode;     // "delete"
};

class Database;

// One prepared SQL statement (RAII: finalized when destroyed). Made by Database::prepare from a
// fixed SQL string; values are bound with the bind_* functions (indexes start at 1).
//
// Blobs and text are bound *without a copy* (SQLITE_STATIC): the bytes must stay alive and
// unchanged until the statement has been stepped and reset. storage.cpp always steps right away.
class Statement {
public:
    enum class Step { Row, Done, Error };

    Statement() = default;
    ~Statement();
    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;
    Statement(Statement&& other) noexcept;
    Statement& operator=(Statement&& other) noexcept;

    [[nodiscard]] bool bind_blob(int index, const unsigned char* data, std::size_t size);
    [[nodiscard]] bool bind_int64(int index, std::int64_t value);
    [[nodiscard]] bool bind_text(int index, const std::string& text);
    [[nodiscard]] bool bind_null(int index);

    // Runs the statement one step: Row (a result row is ready), Done, or Error.
    [[nodiscard]] Step step();
    // The SQLite result code of the last step() (for building a Status).
    [[nodiscard]] int last_result() const { return last_result_; }
    // Back to the start, bindings cleared, ready to run again.
    void reset();

    // Columns of the current row (indexes start at 0).
    [[nodiscard]] bool column_is_null(int index) const;
    [[nodiscard]] bool column_is_blob(int index) const;
    [[nodiscard]] bool column_is_integer(int index) const;
    [[nodiscard]] std::int64_t column_int64(int index) const;
    [[nodiscard]] std::size_t column_size(int index) const;  // bytes of a blob or text
    // Copies a blob column into `out` (out.size() must equal column_size(index)).
    void column_blob(int index, unsigned char* out) const;
    [[nodiscard]] std::string column_text(int index) const;

private:
    friend class Database;
    explicit Statement(sqlite3_stmt* statement) : statement_(statement) {}

    sqlite3_stmt* statement_ = nullptr;
    int last_result_ = 0;
};

// A VAULT database file (RAII: closed when destroyed). Not copyable (one connection, one owner);
// movable. A Database that isn't open refuses every operation.
//
// Use from one thread at a time.
class Database {
public:
    Database() = default;
    ~Database();
    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;
    Database(Database&& other) noexcept;
    Database& operator=(Database&& other) noexcept;

    // Makes a new, empty vault file at `path` (refused if anything is already there): the tables,
    // the header row, the application id and schema version, all in one transaction. On failure
    // the half-made file is removed.
    [[nodiscard]] static Status create(const std::filesystem::path& path, Database& out);
    // Opens an existing vault file. Refuses a file that isn't a SQLite database, a SQLite file
    // that isn't a VAULT, one from a newer VAULT, and one whose tables don't match exactly.
    [[nodiscard]] static Status open(const std::filesystem::path& path, Database& out);

    [[nodiscard]] bool is_open() const { return db_ != nullptr; }
    void close();

    // --- One owner at a time (M16) ---
    // Takes an exclusive lock on the file and keeps it until close(), so no other connection
    // (a second VAULT, another program, a second session in this one) can read or write the
    // file meanwhile. Busy if another connection has the file open in a transaction or holds
    // such a lock itself (after waiting up to the busy timeout, 2 s).
    //
    // How: SQLite's "PRAGMA locking_mode = EXCLUSIVE" makes this connection keep the locks it
    // takes instead of releasing them after each transaction; an empty "BEGIN EXCLUSIVE;
    // COMMIT" then takes the strongest lock (no other reader or writer) right away. The lock is
    // the operating system's own file lock: it disappears with the connection, also when VAULT
    // crashes, so there is never a stale lock to clean up (as there would be with a lock file).
    //
    // Side effect handled here: in exclusive mode SQLite keeps the rollback journal
    // ("<file>-journal", old copies of changed pages) between transactions instead of deleting
    // it. "PRAGMA journal_size_limit = 0" makes it truncate that file to zero bytes after every
    // transaction, so no old page stays in it. (An empty journal file may remain next to the
    // vault after closing; it holds nothing and SQLite ignores it.)
    [[nodiscard]] Status lock_exclusively();

    // --- Records ---
    // Adds the record, or replaces the body of the one with that id (its secret is kept).
    [[nodiscard]] Status put_record(const RecordId& id, const Bytes& body);
    // Every record, ordered by id (i.e. in no meaningful order).
    [[nodiscard]] Status load_records(std::vector<StoredRecord>& out);
    // Deletes the record and, through the foreign key, its secret. NotFound if there was none.
    [[nodiscard]] Status delete_record(const RecordId& id);

    // --- Secrets (a credential's password body) ---
    // Adds or replaces the secret of record `id`. NotFound if there is no such record.
    [[nodiscard]] Status put_secret(const RecordId& id, const SecretBytes& body);
    // Reads the secret of record `id` into `out` (its old contents are wiped). NotFound if none.
    [[nodiscard]] Status get_secret(const RecordId& id, SecretBytes& out);
    // NotFound if there was none.
    [[nodiscard]] Status delete_secret(const RecordId& id);

    // --- Header ---
    [[nodiscard]] Status read_header(Header& out);
    [[nodiscard]] Status write_header(const Header& header);

    // --- Recovery key (R6) ---
    // The recovery row, or std::nullopt if there is none. Corrupt if it is malformed.
    [[nodiscard]] Status read_recovery(std::optional<RecoveryWrap>& out);
    // Adds or replaces it. TooLarge for a salt or key over kMaxHeaderBlobSize.
    [[nodiscard]] Status write_recovery(const RecoveryWrap& recovery);
    // Removes it. Fine if there was none.
    [[nodiscard]] Status delete_recovery();

    // --- Backup (B1) ---
    // Writes a complete copy of this vault file to `target`, which must not exist yet (the
    // caller writes to a temporary name and renames it when this succeeded). Made with SQLite's
    // online backup API on this connection, so it works while the exclusive lock is held and
    // copies the file exactly: the same encryption, header and recovery key. The copy is then
    // checked (quick_check). On failure the half-written copy is removed.
    [[nodiscard]] Status backup_to(const std::filesystem::path& target);

    // --- Inspection (for checks and tests) ---
    [[nodiscard]] Status read_pragmas(Pragmas& out);
    // Every column of every table, as "table.column", sorted.
    [[nodiscard]] Status list_columns(std::vector<std::string>& out);

    // Prepares one fixed SQL statement. `sql` must be a string literal from VAULT's code, never
    // text built from data.
    [[nodiscard]] Status prepare(const char* sql, Statement& out);

private:
    friend class Transaction;
    explicit Database(sqlite3* db) : db_(db) {}

    [[nodiscard]] Status configure();          // safety settings for the connection
    // Application id and layout version (`version` gets it: kOldestSchemaVersion..kSchemaVersion).
    [[nodiscard]] Status check_identity(std::int64_t& version);
    // Tables exactly as VAULT makes them for layout `version`.
    [[nodiscard]] Status check_schema(std::int64_t version);
    [[nodiscard]] Status create_schema();
    // Layout 1 -> 2: adds the recovery table, in one transaction.
    [[nodiscard]] Status upgrade_schema();
    [[nodiscard]] Status exec(const char* sql);  // a fixed statement without values or results
    [[nodiscard]] Status pragma_int(const char* sql, std::int64_t& out);
    [[nodiscard]] Status pragma_text(const char* sql, std::string& out);

    sqlite3* db_ = nullptr;
};

// An RAII transaction: begin() starts it (BEGIN IMMEDIATE, so it holds the write lock from the
// start); commit() makes its changes permanent; if it is destroyed without commit() (an early
// return, an error), everything since begin() is rolled back.
//
// The Database must stay open while a Transaction on it is alive (moving the Database is fine:
// the connection itself stays where it is).
class Transaction {
public:
    Transaction() = default;
    ~Transaction();
    Transaction(const Transaction&) = delete;
    Transaction& operator=(const Transaction&) = delete;
    Transaction(Transaction&& other) noexcept;
    Transaction& operator=(Transaction&& other) noexcept;

    [[nodiscard]] static Status begin(Database& database, Transaction& out);
    [[nodiscard]] Status commit();
    void rollback();
    [[nodiscard]] bool active() const { return db_ != nullptr; }

private:
    sqlite3* db_ = nullptr;
};

}  // namespace vault::core::storage
