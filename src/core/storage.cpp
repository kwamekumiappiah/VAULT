#include "core/storage.h"

#include <sodium.h>
#include <sqlite3.h>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <system_error>
#include <utility>

namespace vault::core::storage {

namespace {

// ---------------------------------------------------------------------------------------------
// The schema. These exact strings are also how open() recognises a VAULT file: SQLite keeps each
// CREATE statement word for word in its `sqlite_schema` table, and check_schema() compares them.
//
// STRICT: each column only accepts its declared type (a BLOB column refuses text or numbers).
// WITHOUT ROWID: the row is stored under its random id, not under a hidden counter that would
// reveal the order (and so the age) of records.
// ---------------------------------------------------------------------------------------------

constexpr const char* kCreateHeader =
    "CREATE TABLE header (id INTEGER PRIMARY KEY CHECK (id = 1), format_version INTEGER NOT NULL, "
    "kdf_algorithm INTEGER, kdf_ops_limit INTEGER, kdf_mem_limit INTEGER, kdf_salt BLOB, wrapped_key BLOB) "
    "STRICT";
constexpr const char* kCreateRecords =
    "CREATE TABLE records (id BLOB NOT NULL PRIMARY KEY CHECK (length(id) = 16), body BLOB NOT NULL) "
    "STRICT, WITHOUT ROWID";
constexpr const char* kCreateSecrets =
    "CREATE TABLE secrets (record_id BLOB NOT NULL PRIMARY KEY REFERENCES records (id) ON DELETE CASCADE, "
    "body BLOB NOT NULL) STRICT, WITHOUT ROWID";
// Layout 2 (R6). Every column NOT NULL: a recovery key is stored completely or not at all.
constexpr const char* kCreateRecovery =
    "CREATE TABLE recovery (id INTEGER PRIMARY KEY CHECK (id = 1), kdf_algorithm INTEGER NOT NULL, "
    "kdf_ops_limit INTEGER NOT NULL, kdf_mem_limit INTEGER NOT NULL, kdf_salt BLOB NOT NULL, "
    "wrapped_key BLOB NOT NULL) STRICT";

// The schema as sqlite_schema lists it (type, name, table), in name order.
struct SchemaRow {
    const char* type;
    const char* name;
    const char* table;
    const char* sql;
};
// Layout 1 (M14), still accepted by open() and upgraded.
constexpr std::array<SchemaRow, 3> kSchemaV1 = {{
    {"table", "header", "header", kCreateHeader},
    {"table", "records", "records", kCreateRecords},
    {"table", "secrets", "secrets", kCreateSecrets},
}};
// Layout 2 (R6): the current one. "records" sorts before "recovery".
constexpr std::array<SchemaRow, 4> kSchema = {{
    {"table", "header", "header", kCreateHeader},
    {"table", "records", "records", kCreateRecords},
    {"table", "recovery", "recovery", kCreateRecovery},
    {"table", "secrets", "secrets", kCreateSecrets},
}};

// PRAGMA values can't be bound as parameters, so these two are written out. They must equal
// kApplicationId (0x56414C54) and kSchemaVersion; create() reads them back and checks.
constexpr const char* kSetApplicationId = "PRAGMA application_id = 1447119956";
constexpr const char* kSetSchemaVersion = "PRAGMA user_version = 2";
static_assert(kSchemaVersion == 2, "update kSetSchemaVersion and the upgrade together with kSchemaVersion");

// SQLite refuses any single string, blob or row larger than this (SQLITE_LIMIT_LENGTH), so a
// damaged or hostile file can't make it allocate huge amounts. Above kMaxBlobSize plus the id.
constexpr int kSqliteLengthLimit = 1024 * 1024;
// How long to wait for a lock another program holds before giving up with Busy.
constexpr int kBusyTimeoutMs = 2000;

// A Status for a failed SQLite call. The message is `what` plus SQLite's fixed description of
// the code (sqlite3_errstr), never sqlite3_errmsg(), which can quote parts of the statement.
Status sqlite_error(int rc, const char* what) {
    ErrorCode code = ErrorCode::Failed;
    switch (rc & 0xFF) {  // the primary code, without the extended bits
    case SQLITE_NOTADB:
        code = ErrorCode::NotAVault;
        break;
    case SQLITE_CORRUPT:
        code = ErrorCode::Corrupt;
        break;
    case SQLITE_BUSY:
    case SQLITE_LOCKED:
        code = ErrorCode::Busy;
        break;
    case SQLITE_TOOBIG:
        code = ErrorCode::TooLarge;
        break;
    case SQLITE_CANTOPEN:
        code = ErrorCode::CantOpen;
        break;
    default:
        break;
    }
    return Status(code, std::string(what) + " (SQLite: " + sqlite3_errstr(rc) + ")");
}

// Prepares and runs a fixed statement to the end, ignoring any result rows.
Status run(sqlite3* db, const char* sql, const char* what) {
    sqlite3_stmt* statement = nullptr;
    const char* tail = nullptr;
    int rc = sqlite3_prepare_v3(db, sql, -1, 0, &statement, &tail);
    if (rc != SQLITE_OK || statement == nullptr) {
        sqlite3_finalize(statement);
        return sqlite_error(rc == SQLITE_OK ? SQLITE_MISUSE : rc, what);
    }
    while ((rc = sqlite3_step(statement)) == SQLITE_ROW) {
    }
    sqlite3_finalize(statement);
    return rc == SQLITE_DONE ? Status() : sqlite_error(rc, what);
}

void remove_file_and_journal(const std::filesystem::path& path) {
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
    std::filesystem::path journal = path;
    journal += "-journal";
    std::filesystem::remove(journal, ignored);
}

// Opens the SQLite connection with explicit flags:
//   READWRITE (+ CREATE only for create()), NOFOLLOW (refuse a symbolic link, which could point
//   anywhere), FULLMUTEX (safe even if misused from two threads), PRIVATECACHE (no cache shared
//   with other connections), EXRESCODE (detailed error codes). No URI flag: the path is a path.
Status open_connection(const std::filesystem::path& path, bool create, sqlite3*& out) {
    out = nullptr;
    int flags = SQLITE_OPEN_READWRITE | SQLITE_OPEN_NOFOLLOW | SQLITE_OPEN_FULLMUTEX |
                SQLITE_OPEN_PRIVATECACHE | SQLITE_OPEN_EXRESCODE;
    if (create) {
        flags |= SQLITE_OPEN_CREATE;
    }
    // SQLite on Windows takes the file name as UTF-8, which is what u8string() gives (C++17).
    const std::string name = path.u8string();
    sqlite3* db = nullptr;
    const int rc = sqlite3_open_v2(name.c_str(), &db, flags, nullptr);
    if (rc != SQLITE_OK) {
        sqlite3_close_v2(db);  // SQLite may hand back a handle even on failure; closing null is fine
        return sqlite_error(rc, "Could not open the vault file");
    }
    // Connection-level hardening, before anything is read from the file:
    //  - DEFENSIVE: no writing SQLite's internal tables or other tricks that can corrupt a file;
    //  - no triggers, no views, schema not trusted: VAULT's schema has none, and a hostile file
    //    could otherwise hide code there (check_schema() also refuses any extra object);
    //  - no double-quoted strings (a classic source of silent mistakes);
    //  - no loading extensions, no ATTACH (no second file can be pulled in);
    //  - a length limit, so a crafted file can't make SQLite allocate huge blobs.
    int ignored = 0;
    sqlite3_db_config(db, SQLITE_DBCONFIG_DEFENSIVE, 1, &ignored);
    sqlite3_db_config(db, SQLITE_DBCONFIG_ENABLE_TRIGGER, 0, &ignored);
    sqlite3_db_config(db, SQLITE_DBCONFIG_ENABLE_VIEW, 0, &ignored);
    sqlite3_db_config(db, SQLITE_DBCONFIG_TRUSTED_SCHEMA, 0, &ignored);
    sqlite3_db_config(db, SQLITE_DBCONFIG_DQS_DML, 0, &ignored);
    sqlite3_db_config(db, SQLITE_DBCONFIG_DQS_DDL, 0, &ignored);
    sqlite3_db_config(db, SQLITE_DBCONFIG_ENABLE_LOAD_EXTENSION, 0, &ignored);
    sqlite3_limit(db, SQLITE_LIMIT_ATTACHED, 0);
    sqlite3_limit(db, SQLITE_LIMIT_LENGTH, kSqliteLengthLimit);
    sqlite3_busy_timeout(db, kBusyTimeoutMs);
    out = db;
    return Status();
}

bool valid_id_size(std::size_t size) { return size == kRecordIdSize; }

}  // namespace

FileKind peek_file_kind(const std::filesystem::path& path) {
    std::error_code error;
    if (!std::filesystem::is_regular_file(std::filesystem::symlink_status(path, error))) {
        return FileKind::Missing;
    }
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return FileKind::Missing;
    }
    // The header layout is fixed by SQLite (sqlite.org/fileformat.html): 16 bytes of magic text,
    // then big-endian numbers, among them user_version at 60 and application_id at 68.
    std::array<unsigned char, 100> header{};
    file.read(reinterpret_cast<char*>(header.data()), static_cast<std::streamsize>(header.size()));
    if (file.gcount() != static_cast<std::streamsize>(header.size())) {
        return FileKind::NotSqlite;  // too short to be a database
    }
    static constexpr char kMagic[] = "SQLite format 3";  // 15 letters and the closing 0: 16 bytes
    if (std::memcmp(header.data(), kMagic, sizeof kMagic) != 0) {
        return FileKind::NotSqlite;
    }
    const auto big_endian = [&header](std::size_t at) {
        return static_cast<std::uint32_t>(header[at]) << 24 | static_cast<std::uint32_t>(header[at + 1]) << 16 |
               static_cast<std::uint32_t>(header[at + 2]) << 8 | static_cast<std::uint32_t>(header[at + 3]);
    };
    if (big_endian(68) != static_cast<std::uint32_t>(kApplicationId)) {
        return FileKind::NotVault;
    }
    if (big_endian(60) > static_cast<std::uint32_t>(kSchemaVersion)) {
        return FileKind::NewerVault;
    }
    return FileKind::Vault;
}

// ---------------------------------------------------------------------------------------------
// Record ids
// ---------------------------------------------------------------------------------------------

RecordId new_record_id() {
    RecordId id{};
    randombytes_buf(id.data(), id.size());
    return id;
}

// ---------------------------------------------------------------------------------------------
// Statement
// ---------------------------------------------------------------------------------------------

Statement::~Statement() { sqlite3_finalize(statement_); }  // finalizing null is a no-op

Statement::Statement(Statement&& other) noexcept
    : statement_(std::exchange(other.statement_, nullptr)), last_result_(other.last_result_) {}

Statement& Statement::operator=(Statement&& other) noexcept {
    if (this != &other) {
        sqlite3_finalize(statement_);
        statement_ = std::exchange(other.statement_, nullptr);
        last_result_ = other.last_result_;
    }
    return *this;
}

bool Statement::bind_blob(int index, const unsigned char* data, std::size_t size) {
    if (statement_ == nullptr) {
        return false;
    }
    if (size == 0) {
        // A null pointer would bind SQL NULL; an empty blob is a zero-length blob.
        return sqlite3_bind_zeroblob(statement_, index, 0) == SQLITE_OK;
    }
    // SQLITE_STATIC: SQLite uses the caller's bytes in place instead of making its own copy
    // (for a secret, one less copy in memory). The caller keeps them alive until the step.
    return sqlite3_bind_blob64(statement_, index, data, static_cast<sqlite3_uint64>(size), SQLITE_STATIC) ==
           SQLITE_OK;
}

bool Statement::bind_int64(int index, std::int64_t value) {
    return statement_ != nullptr && sqlite3_bind_int64(statement_, index, value) == SQLITE_OK;
}

bool Statement::bind_text(int index, const std::string& text) {
    return statement_ != nullptr &&
           sqlite3_bind_text64(statement_, index, text.data(), static_cast<sqlite3_uint64>(text.size()),
                               SQLITE_STATIC, SQLITE_UTF8) == SQLITE_OK;
}

bool Statement::bind_null(int index) {
    return statement_ != nullptr && sqlite3_bind_null(statement_, index) == SQLITE_OK;
}

Statement::Step Statement::step() {
    if (statement_ == nullptr) {
        last_result_ = SQLITE_MISUSE;
        return Step::Error;
    }
    last_result_ = sqlite3_step(statement_);
    if (last_result_ == SQLITE_ROW) {
        return Step::Row;
    }
    return last_result_ == SQLITE_DONE ? Step::Done : Step::Error;
}

void Statement::reset() {
    if (statement_ != nullptr) {
        sqlite3_reset(statement_);
        sqlite3_clear_bindings(statement_);  // drop the pointers to the caller's bytes
    }
}

bool Statement::column_is_null(int index) const { return sqlite3_column_type(statement_, index) == SQLITE_NULL; }
bool Statement::column_is_blob(int index) const { return sqlite3_column_type(statement_, index) == SQLITE_BLOB; }
bool Statement::column_is_integer(int index) const {
    return sqlite3_column_type(statement_, index) == SQLITE_INTEGER;
}
std::int64_t Statement::column_int64(int index) const { return sqlite3_column_int64(statement_, index); }

std::size_t Statement::column_size(int index) const {
    const int size = sqlite3_column_bytes(statement_, index);
    return size > 0 ? static_cast<std::size_t>(size) : 0;
}

void Statement::column_blob(int index, unsigned char* out) const {
    const void* data = sqlite3_column_blob(statement_, index);
    const std::size_t size = column_size(index);
    if (data != nullptr && size > 0) {
        std::memcpy(out, data, size);
    }
}

std::string Statement::column_text(int index) const {
    const unsigned char* text = sqlite3_column_text(statement_, index);
    if (text == nullptr) {
        return {};
    }
    return std::string(reinterpret_cast<const char*>(text), column_size(index));
}

// ---------------------------------------------------------------------------------------------
// Database: opening and creating
// ---------------------------------------------------------------------------------------------

Database::~Database() { close(); }

Database::Database(Database&& other) noexcept : db_(std::exchange(other.db_, nullptr)) {}

Database& Database::operator=(Database&& other) noexcept {
    if (this != &other) {
        close();
        db_ = std::exchange(other.db_, nullptr);
    }
    return *this;
}

void Database::close() {
    if (db_ != nullptr) {
        // close_v2: if a Statement is still alive somewhere, SQLite finishes closing when it is
        // finalized instead of failing.
        sqlite3_close_v2(db_);
        db_ = nullptr;
    }
}

Status Database::create(const std::filesystem::path& path, Database& out) {
    out.close();
    std::error_code error;
    if (std::filesystem::symlink_status(path, error).type() != std::filesystem::file_type::not_found) {
        return Status(ErrorCode::AlreadyExists, "Something already exists at the new vault's path");
    }
    sqlite3* handle = nullptr;
    if (Status status = open_connection(path, true, handle); !status.ok()) {
        return status;
    }
    Database db(handle);
    // Another program could have made a file there in the meantime. Only an empty database is
    // ours to fill (and, if something fails from here on, ours to remove); anything else is left
    // exactly as it is.
    std::int64_t pages = 0;
    if (Status status = db.pragma_int("PRAGMA page_count", pages); !status.ok() || pages != 0) {
        return Status(ErrorCode::AlreadyExists, "Something already exists at the new vault's path");
    }
    Status status = db.configure();
    if (status.ok()) {
        status = db.create_schema();
    }
    std::int64_t version = 0;
    if (status.ok()) {  // read everything back, exactly as open() would
        status = db.check_identity(version);
    }
    if (status.ok() && version != kSchemaVersion) {
        status = Status(ErrorCode::Failed, "SQLite did not store VAULT's layout version");
    }
    if (status.ok()) {
        status = db.check_schema(version);
    }
    if (!status.ok()) {
        db.close();
        remove_file_and_journal(path);
        return status;
    }
    out = std::move(db);
    return Status();
}

Status Database::backup_to(const std::filesystem::path& target) {
    if (db_ == nullptr) {
        return Status(ErrorCode::Invalid, "The vault file isn't open");
    }
    std::error_code error;
    if (std::filesystem::exists(std::filesystem::symlink_status(target, error))) {
        return Status(ErrorCode::AlreadyExists, "Something already exists at the backup's path");
    }
    sqlite3* copy = nullptr;
    if (Status status = open_connection(target, true, copy); !status.ok()) {
        return status;
    }
    Status status;
    sqlite3_backup* backup = sqlite3_backup_init(copy, "main", db_, "main");
    if (backup == nullptr) {
        status = sqlite_error(sqlite3_extended_errcode(copy), "Could not start the backup");
    } else {
        const int stepped = sqlite3_backup_step(backup, -1);  // every page at once
        const int finished = sqlite3_backup_finish(backup);
        if (stepped != SQLITE_DONE) {
            status = sqlite_error(stepped, "Could not write the backup");
        } else if (finished != SQLITE_OK) {
            status = sqlite_error(finished, "Could not write the backup");
        }
    }
    if (status.ok()) {
        Database written(copy);
        copy = nullptr;
        std::string result;
        status = written.pragma_text("PRAGMA quick_check", result);
        if (status.ok() && result != "ok") {
            status = Status(ErrorCode::Corrupt, "The backup didn't read back correctly");
        }
        written.close();
    } else {
        sqlite3_close_v2(copy);
    }
    if (!status.ok()) {
        remove_file_and_journal(target);
    }
    return status;
}

Status Database::open(const std::filesystem::path& path, Database& out) {
    out.close();
    std::error_code error;
    if (!std::filesystem::is_regular_file(std::filesystem::symlink_status(path, error))) {
        return Status(ErrorCode::CantOpen, "The vault file doesn't exist or isn't a regular file");
    }
    sqlite3* handle = nullptr;
    if (Status status = open_connection(path, false, handle); !status.ok()) {
        return status;
    }
    Database db(handle);
    // Identity first, before anything writes to the file: a file that isn't ours stays untouched.
    std::int64_t version = 0;
    Status status = db.check_identity(version);
    if (status.ok()) {
        status = db.configure();
    }
    if (status.ok()) {
        std::string result;
        status = db.pragma_text("PRAGMA quick_check", result);
        if (status.ok() && result != "ok") {
            status = Status(ErrorCode::Corrupt, "The vault file is damaged (quick_check failed)");
        }
    }
    if (status.ok()) {
        status = db.check_schema(version);
    }
    // An older layout is checked exactly as it was made, then upgraded, then checked again.
    if (status.ok() && version < kSchemaVersion) {
        status = db.upgrade_schema();
        if (status.ok()) {
            status = db.check_identity(version);
        }
        if (status.ok() && version != kSchemaVersion) {
            status = Status(ErrorCode::Failed, "Could not upgrade the vault file's layout");
        }
        if (status.ok()) {
            status = db.check_schema(version);
        }
    }
    if (status.ok()) {
        Header header;
        status = db.read_header(header);
    }
    if (!status.ok()) {
        return status;  // `db` closes itself
    }
    out = std::move(db);
    return Status();
}

Status Database::lock_exclusively() {
    if (db_ == nullptr) {
        return Status(ErrorCode::Invalid, "The vault file is not open");
    }
    // The journal limit first, so not even the first transaction leaves old pages behind.
    std::int64_t limit = -1;
    if (Status status = pragma_int("PRAGMA journal_size_limit = 0", limit); !status.ok()) {
        return status;
    }
    std::string mode;
    if (Status status = pragma_text("PRAGMA locking_mode = EXCLUSIVE", mode); !status.ok()) {
        return status;
    }
    if (limit != 0 || mode != "exclusive") {
        return Status(ErrorCode::Failed, "SQLite did not accept VAULT's locking settings");
    }
    // Take the lock now (not at the first write), so a second owner is turned away at once.
    // With nothing to write, COMMIT ends the transaction but, in exclusive mode, keeps the lock.
    Status status = run(db_, "BEGIN EXCLUSIVE", "Could not lock the vault file");
    if (status.ok()) {
        status = run(db_, "COMMIT", "Could not lock the vault file");
    }
    if (!status.ok()) {
        if (sqlite3_get_autocommit(db_) == 0) {
            static_cast<void>(run(db_, "ROLLBACK", "Could not undo the changes"));
        }
        // Back to normal locking, so a connection that failed to lock doesn't half-hold a lock.
        static_cast<void>(pragma_text("PRAGMA locking_mode = NORMAL", mode));
        return status;
    }
    return Status();
}

Status Database::configure() {
    // secure_delete: deleted data is overwritten with zeros in the file, not just marked free.
    // temp_store=MEMORY: SQLite's temporary data never goes to a temporary file on disk.
    // journal_mode=DELETE: the rollback journal (which holds old copies of changed pages) is
    //   deleted after each transaction; no WAL file that keeps old pages around for longer.
    // foreign_keys: deleting a record deletes its secret (ON DELETE CASCADE); off by default.
    // synchronous=FULL: a transaction is on disk before COMMIT returns (survives a power cut).
    // cell_size_check: extra checks while reading pages, against damaged or crafted files.
    static constexpr const char* kSettings[] = {
        "PRAGMA foreign_keys = ON", "PRAGMA secure_delete = ON", "PRAGMA temp_store = MEMORY",
        "PRAGMA synchronous = FULL", "PRAGMA cell_size_check = ON", "PRAGMA trusted_schema = OFF",
    };
    for (const char* sql : kSettings) {
        if (Status status = exec(sql); !status.ok()) {
            return status;
        }
    }
    std::string mode;
    if (Status status = pragma_text("PRAGMA journal_mode = DELETE", mode); !status.ok()) {
        return status;
    }
    // Settings that fail quietly (SQLite ignores an unknown or refused pragma) would leave the
    // file less safe than promised, so each is read back.
    Pragmas actual;
    if (Status status = read_pragmas(actual); !status.ok()) {
        return status;
    }
    if (!actual.foreign_keys || !actual.secure_delete || actual.temp_store != 2 || actual.journal_mode != "delete") {
        return Status(ErrorCode::Failed, "SQLite did not accept VAULT's safety settings");
    }
    return Status();
}

Status Database::check_identity(std::int64_t& version_out) {
    version_out = 0;
    std::int64_t application_id = 0;
    if (Status status = pragma_int("PRAGMA application_id", application_id); !status.ok()) {
        if (status.code() == ErrorCode::NotAVault || status.code() == ErrorCode::Corrupt) {
            return Status(ErrorCode::NotAVault, "The file is not a VAULT file");
        }
        return status;
    }
    if (application_id != kApplicationId) {
        return Status(ErrorCode::NotAVault, "The file is not a VAULT file");
    }
    std::int64_t version = 0;
    if (Status status = pragma_int("PRAGMA user_version", version); !status.ok()) {
        return status;
    }
    if (version > kSchemaVersion) {
        return Status(ErrorCode::NewerVersion, "The vault file was made by a newer version of VAULT");
    }
    if (version < kOldestSchemaVersion) {
        return Status(ErrorCode::Corrupt, "The vault file has an unknown layout version");
    }
    version_out = version;
    return Status();
}

Status Database::check_schema(std::int64_t version) {
    // Everything in the file's schema, by name: it must be exactly VAULT's tables for that layout,
    // created by VAULT's own statements. Anything extra (a trigger, a view, an index, another
    // table) or different (a changed column) means the file wasn't made by VAULT and is refused.
    const SchemaRow* schema = nullptr;
    std::size_t schema_size = 0;
    if (version == kSchemaVersion) {
        schema = kSchema.data();
        schema_size = kSchema.size();
    } else if (version == 1) {
        schema = kSchemaV1.data();
        schema_size = kSchemaV1.size();
    } else {
        return Status(ErrorCode::Corrupt, "The vault file has an unknown layout version");
    }
    Statement statement;
    if (Status status = prepare("SELECT type, name, tbl_name, sql FROM sqlite_schema ORDER BY name", statement);
        !status.ok()) {
        return status;
    }
    std::size_t row = 0;
    Statement::Step step;
    while ((step = statement.step()) == Statement::Step::Row) {
        if (row >= schema_size) {
            return Status(ErrorCode::Corrupt, "The vault file contains unexpected tables or objects");
        }
        const SchemaRow& expected = schema[row];
        if (statement.column_text(0) != expected.type || statement.column_text(1) != expected.name ||
            statement.column_text(2) != expected.table || statement.column_text(3) != expected.sql) {
            return Status(ErrorCode::Corrupt, "The vault file's tables don't match VAULT's layout");
        }
        ++row;
    }
    if (step == Statement::Step::Error) {
        return sqlite_error(statement.last_result(), "Could not read the vault file's layout");
    }
    if (row != schema_size) {
        return Status(ErrorCode::Corrupt, "The vault file is missing tables");
    }
    return Status();
}

Status Database::upgrade_schema() {
    // Only 1 -> 2 exists. Both statements in one transaction: if either fails, the file stays a
    // complete version-1 file.
    Transaction transaction;
    if (Status status = Transaction::begin(*this, transaction); !status.ok()) {
        return status;
    }
    for (const char* sql : {kCreateRecovery, kSetSchemaVersion}) {
        if (Status status = exec(sql); !status.ok()) {
            return status;  // `transaction` rolls back
        }
    }
    return transaction.commit();
}

Status Database::create_schema() {
    Transaction transaction;
    if (Status status = Transaction::begin(*this, transaction); !status.ok()) {
        return status;
    }
    for (const char* sql :
         {kCreateHeader, kCreateRecords, kCreateSecrets, kCreateRecovery, kSetApplicationId, kSetSchemaVersion}) {
        if (Status status = exec(sql); !status.ok()) {
            return status;  // `transaction` rolls back
        }
    }
    Statement insert;
    if (Status status = prepare("INSERT INTO header (id, format_version) VALUES (1, ?1)", insert); !status.ok()) {
        return status;
    }
    if (!insert.bind_int64(1, kFormatVersion) || insert.step() != Statement::Step::Done) {
        return sqlite_error(insert.last_result(), "Could not write the vault header");
    }
    return transaction.commit();
}

// ---------------------------------------------------------------------------------------------
// Database: small helpers
// ---------------------------------------------------------------------------------------------

Status Database::prepare(const char* sql, Statement& out) {
    out = Statement();
    if (db_ == nullptr) {
        return Status(ErrorCode::Invalid, "The vault file is not open");
    }
    sqlite3_stmt* statement = nullptr;
    const char* tail = nullptr;
    const int rc = sqlite3_prepare_v3(db_, sql, -1, 0, &statement, &tail);
    if (rc != SQLITE_OK) {
        sqlite3_finalize(statement);
        return sqlite_error(rc, "Could not prepare a database statement");
    }
    // Exactly one statement: nothing (not even a second statement) may follow it.
    if (statement == nullptr || tail == nullptr || *tail != '\0') {
        sqlite3_finalize(statement);
        return Status(ErrorCode::Invalid, "Expected exactly one SQL statement");
    }
    out = Statement(statement);
    return Status();
}

Status Database::exec(const char* sql) {
    if (db_ == nullptr) {
        return Status(ErrorCode::Invalid, "The vault file is not open");
    }
    return run(db_, sql, "A database command failed");
}

Status Database::pragma_int(const char* sql, std::int64_t& out) {
    Statement statement;
    if (Status status = prepare(sql, statement); !status.ok()) {
        return status;
    }
    if (statement.step() != Statement::Step::Row || !statement.column_is_integer(0)) {
        return sqlite_error(statement.last_result() == SQLITE_ROW ? SQLITE_MISMATCH : statement.last_result(),
                            "Could not read a database setting");
    }
    out = statement.column_int64(0);
    return Status();
}

Status Database::pragma_text(const char* sql, std::string& out) {
    Statement statement;
    if (Status status = prepare(sql, statement); !status.ok()) {
        return status;
    }
    if (statement.step() != Statement::Step::Row) {
        return sqlite_error(statement.last_result(), "Could not read a database setting");
    }
    out = statement.column_text(0);
    return Status();
}

Status Database::read_pragmas(Pragmas& out) {
    std::int64_t value = 0;
    if (Status status = pragma_int("PRAGMA foreign_keys", value); !status.ok()) {
        return status;
    }
    out.foreign_keys = value == 1;
    if (Status status = pragma_int("PRAGMA secure_delete", value); !status.ok()) {
        return status;
    }
    out.secure_delete = value == 1;
    if (Status status = pragma_int("PRAGMA temp_store", out.temp_store); !status.ok()) {
        return status;
    }
    std::string mode;
    if (Status status = pragma_text("PRAGMA journal_mode", mode); !status.ok()) {
        return status;
    }
    std::transform(mode.begin(), mode.end(), mode.begin(),
                   [](unsigned char c) { return static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c); });
    out.journal_mode = mode;
    return Status();
}

Status Database::list_columns(std::vector<std::string>& out) {
    out.clear();
    Statement statement;
    if (Status status = prepare("SELECT m.name, p.name FROM sqlite_schema AS m, pragma_table_info(m.name) AS p "
                                "WHERE m.type = 'table' ORDER BY m.name, p.name",
                                statement);
        !status.ok()) {
        return status;
    }
    Statement::Step step;
    while ((step = statement.step()) == Statement::Step::Row) {
        out.push_back(statement.column_text(0) + "." + statement.column_text(1));
    }
    return step == Statement::Step::Done ? Status() : sqlite_error(statement.last_result(), "Could not list columns");
}

// ---------------------------------------------------------------------------------------------
// Database: records
// ---------------------------------------------------------------------------------------------

Status Database::put_record(const RecordId& id, const Bytes& body) {
    if (body.empty()) {
        return Status(ErrorCode::Invalid, "A record body can't be empty");
    }
    if (body.size() > kMaxBlobSize) {
        return Status(ErrorCode::TooLarge, "A record body is too large");
    }
    // An upsert, not INSERT OR REPLACE: REPLACE would delete the old row first, and with it (by
    // the foreign key) the credential's password.
    Statement statement;
    if (Status status = prepare("INSERT INTO records (id, body) VALUES (?1, ?2) "
                                "ON CONFLICT (id) DO UPDATE SET body = excluded.body",
                                statement);
        !status.ok()) {
        return status;
    }
    if (!statement.bind_blob(1, id.data(), id.size()) || !statement.bind_blob(2, body.data(), body.size())) {
        return Status(ErrorCode::Failed, "Could not prepare the record for saving");
    }
    if (statement.step() != Statement::Step::Done) {
        return sqlite_error(statement.last_result(), "Could not save a record");
    }
    return Status();
}

Status Database::load_records(std::vector<StoredRecord>& out) {
    out.clear();
    Statement statement;
    if (Status status = prepare("SELECT id, body FROM records ORDER BY id", statement); !status.ok()) {
        return status;
    }
    Statement::Step step;
    while ((step = statement.step()) == Statement::Step::Row) {
        // The table's rules (STRICT, CHECK) already guarantee this for a file VAULT wrote; a file
        // changed behind VAULT's back gets checked again here.
        if (!statement.column_is_blob(0) || !valid_id_size(statement.column_size(0)) ||
            !statement.column_is_blob(1)) {
            out.clear();
            return Status(ErrorCode::Corrupt, "A record in the vault file is damaged");
        }
        const std::size_t size = statement.column_size(1);
        if (size == 0 || size > kMaxBlobSize) {
            out.clear();
            return Status(size == 0 ? ErrorCode::Corrupt : ErrorCode::TooLarge, "A record in the vault file has a bad size");
        }
        StoredRecord record;
        statement.column_blob(0, record.id.data());
        record.body.resize(size);
        statement.column_blob(1, record.body.data());
        out.push_back(std::move(record));
    }
    if (step == Statement::Step::Error) {
        out.clear();
        return sqlite_error(statement.last_result(), "Could not read the records");
    }
    return Status();
}

Status Database::delete_record(const RecordId& id) {
    Statement statement;
    if (Status status = prepare("DELETE FROM records WHERE id = ?1", statement); !status.ok()) {
        return status;
    }
    if (!statement.bind_blob(1, id.data(), id.size())) {
        return Status(ErrorCode::Failed, "Could not prepare the delete");
    }
    if (statement.step() != Statement::Step::Done) {
        return sqlite_error(statement.last_result(), "Could not delete a record");
    }
    if (sqlite3_changes64(db_) == 0) {
        return Status(ErrorCode::NotFound, "No record has that id");
    }
    return Status();
}

// ---------------------------------------------------------------------------------------------
// Database: secrets
// ---------------------------------------------------------------------------------------------

Status Database::put_secret(const RecordId& id, const SecretBytes& body) {
    if (body.empty()) {
        return Status(ErrorCode::Invalid, "A secret body can't be empty");
    }
    if (body.size() > kMaxBlobSize) {
        return Status(ErrorCode::TooLarge, "A secret body is too large");
    }
    Statement statement;
    if (Status status = prepare("INSERT INTO secrets (record_id, body) VALUES (?1, ?2) "
                                "ON CONFLICT (record_id) DO UPDATE SET body = excluded.body",
                                statement);
        !status.ok()) {
        return status;
    }
    if (!statement.bind_blob(1, id.data(), id.size()) || !statement.bind_blob(2, body.data(), body.size())) {
        return Status(ErrorCode::Failed, "Could not prepare the secret for saving");
    }
    if (statement.step() != Statement::Step::Done) {
        if (statement.last_result() == SQLITE_CONSTRAINT_FOREIGNKEY) {
            return Status(ErrorCode::NotFound, "No record has that id");
        }
        return sqlite_error(statement.last_result(), "Could not save a secret");
    }
    return Status();
}

Status Database::get_secret(const RecordId& id, SecretBytes& out) {
    out.clear();
    Statement statement;
    if (Status status = prepare("SELECT body FROM secrets WHERE record_id = ?1", statement); !status.ok()) {
        return status;
    }
    if (!statement.bind_blob(1, id.data(), id.size())) {
        return Status(ErrorCode::Failed, "Could not prepare the secret lookup");
    }
    const Statement::Step step = statement.step();
    if (step == Statement::Step::Done) {
        return Status(ErrorCode::NotFound, "No secret for that id");
    }
    if (step == Statement::Step::Error) {
        return sqlite_error(statement.last_result(), "Could not read a secret");
    }
    const std::size_t size = statement.column_size(0);
    if (!statement.column_is_blob(0) || size == 0 || size > kMaxBlobSize) {
        return Status(ErrorCode::Corrupt, "A secret in the vault file is damaged");
    }
    // Sized once and filled in place, so the secret never sits in memory that is freed unwiped.
    SecretBytes secret(size);
    statement.column_blob(0, secret.data());
    out = std::move(secret);
    return Status();
}

Status Database::delete_secret(const RecordId& id) {
    Statement statement;
    if (Status status = prepare("DELETE FROM secrets WHERE record_id = ?1", statement); !status.ok()) {
        return status;
    }
    if (!statement.bind_blob(1, id.data(), id.size())) {
        return Status(ErrorCode::Failed, "Could not prepare the delete");
    }
    if (statement.step() != Statement::Step::Done) {
        return sqlite_error(statement.last_result(), "Could not delete a secret");
    }
    if (sqlite3_changes64(db_) == 0) {
        return Status(ErrorCode::NotFound, "No secret for that id");
    }
    return Status();
}

// ---------------------------------------------------------------------------------------------
// Database: header
// ---------------------------------------------------------------------------------------------

Status Database::read_header(Header& out) {
    Statement statement;
    if (Status status = prepare("SELECT format_version, kdf_algorithm, kdf_ops_limit, kdf_mem_limit, kdf_salt, "
                                "wrapped_key FROM header WHERE id = 1",
                                statement);
        !status.ok()) {
        return status;
    }
    const Statement::Step step = statement.step();
    if (step == Statement::Step::Error) {
        return sqlite_error(statement.last_result(), "Could not read the vault header");
    }
    if (step == Statement::Step::Done) {
        return Status(ErrorCode::Corrupt, "The vault file has no header");
    }
    Header header;
    if (!statement.column_is_integer(0)) {
        return Status(ErrorCode::Corrupt, "The vault header is damaged");
    }
    header.format_version = statement.column_int64(0);
    if (header.format_version > kFormatVersion) {
        return Status(ErrorCode::NewerVersion, "The vault file was made by a newer version of VAULT");
    }
    if (header.format_version < 1) {
        return Status(ErrorCode::Corrupt, "The vault header is damaged");
    }
    std::optional<std::int64_t>* numbers[] = {&header.kdf_algorithm, &header.kdf_ops_limit, &header.kdf_mem_limit};
    for (int i = 0; i < 3; ++i) {
        const int column = 1 + i;
        if (statement.column_is_integer(column)) {
            *numbers[i] = statement.column_int64(column);
        } else if (!statement.column_is_null(column)) {
            return Status(ErrorCode::Corrupt, "The vault header is damaged");
        }
    }
    std::optional<Bytes>* blobs[] = {&header.kdf_salt, &header.wrapped_key};
    for (int i = 0; i < 2; ++i) {
        const int column = 4 + i;
        if (statement.column_is_blob(column)) {
            const std::size_t size = statement.column_size(column);
            if (size > kMaxHeaderBlobSize) {
                return Status(ErrorCode::Corrupt, "The vault header is damaged");
            }
            Bytes bytes(size);
            statement.column_blob(column, bytes.data());
            *blobs[i] = std::move(bytes);
        } else if (!statement.column_is_null(column)) {
            return Status(ErrorCode::Corrupt, "The vault header is damaged");
        }
    }
    out = std::move(header);
    return Status();
}

Status Database::write_header(const Header& header) {
    if (header.format_version < 1 || header.format_version > kFormatVersion) {
        return Status(ErrorCode::Invalid, "Unsupported vault format version");
    }
    if ((header.kdf_salt && header.kdf_salt->size() > kMaxHeaderBlobSize) ||
        (header.wrapped_key && header.wrapped_key->size() > kMaxHeaderBlobSize)) {
        return Status(ErrorCode::TooLarge, "A vault header value is too large");
    }
    Statement statement;
    if (Status status = prepare("UPDATE header SET format_version = ?1, kdf_algorithm = ?2, kdf_ops_limit = ?3, "
                                "kdf_mem_limit = ?4, kdf_salt = ?5, wrapped_key = ?6 WHERE id = 1",
                                statement);
        !status.ok()) {
        return status;
    }
    bool bound = statement.bind_int64(1, header.format_version);
    const std::optional<std::int64_t>* numbers[] = {&header.kdf_algorithm, &header.kdf_ops_limit, &header.kdf_mem_limit};
    for (int i = 0; i < 3; ++i) {
        bound = bound && (*numbers[i] ? statement.bind_int64(2 + i, **numbers[i]) : statement.bind_null(2 + i));
    }
    const std::optional<Bytes>* blobs[] = {&header.kdf_salt, &header.wrapped_key};
    for (int i = 0; i < 2; ++i) {
        bound = bound && (*blobs[i] ? statement.bind_blob(5 + i, (*blobs[i])->data(), (*blobs[i])->size())
                                    : statement.bind_null(5 + i));
    }
    if (!bound) {
        return Status(ErrorCode::Failed, "Could not prepare the vault header for saving");
    }
    if (statement.step() != Statement::Step::Done) {
        return sqlite_error(statement.last_result(), "Could not save the vault header");
    }
    if (sqlite3_changes64(db_) != 1) {
        return Status(ErrorCode::Corrupt, "The vault file has no header");
    }
    return Status();
}

// ---------------------------------------------------------------------------------------------
// Database: recovery key (R6)
// ---------------------------------------------------------------------------------------------

Status Database::read_recovery(std::optional<RecoveryWrap>& out) {
    out.reset();
    Statement statement;
    if (Status status = prepare("SELECT kdf_algorithm, kdf_ops_limit, kdf_mem_limit, kdf_salt, wrapped_key "
                                "FROM recovery WHERE id = 1",
                                statement);
        !status.ok()) {
        return status;
    }
    const Statement::Step step = statement.step();
    if (step == Statement::Step::Error) {
        return sqlite_error(statement.last_result(), "Could not read the recovery key");
    }
    if (step == Statement::Step::Done) {
        return Status();  // no recovery key
    }
    // STRICT and NOT NULL already guarantee the types for a file VAULT wrote; checked again for a
    // file changed behind VAULT's back.
    RecoveryWrap recovery;
    std::int64_t* numbers[] = {&recovery.kdf_algorithm, &recovery.kdf_ops_limit, &recovery.kdf_mem_limit};
    for (int i = 0; i < 3; ++i) {
        if (!statement.column_is_integer(i)) {
            return Status(ErrorCode::Corrupt, "The recovery key is damaged");
        }
        *numbers[i] = statement.column_int64(i);
    }
    Bytes* blobs[] = {&recovery.kdf_salt, &recovery.wrapped_key};
    for (int i = 0; i < 2; ++i) {
        const int column = 3 + i;
        const std::size_t size = statement.column_size(column);
        if (!statement.column_is_blob(column) || size == 0 || size > kMaxHeaderBlobSize) {
            return Status(ErrorCode::Corrupt, "The recovery key is damaged");
        }
        blobs[i]->resize(size);
        statement.column_blob(column, blobs[i]->data());
    }
    out = std::move(recovery);
    return Status();
}

Status Database::write_recovery(const RecoveryWrap& recovery) {
    if (recovery.kdf_salt.empty() || recovery.wrapped_key.empty()) {
        return Status(ErrorCode::Invalid, "A recovery key needs its salt and wrapped key");
    }
    if (recovery.kdf_salt.size() > kMaxHeaderBlobSize || recovery.wrapped_key.size() > kMaxHeaderBlobSize) {
        return Status(ErrorCode::TooLarge, "A recovery key value is too large");
    }
    Statement statement;
    if (Status status = prepare("INSERT INTO recovery (id, kdf_algorithm, kdf_ops_limit, kdf_mem_limit, kdf_salt, "
                                "wrapped_key) VALUES (1, ?1, ?2, ?3, ?4, ?5) ON CONFLICT (id) DO UPDATE SET "
                                "kdf_algorithm = excluded.kdf_algorithm, kdf_ops_limit = excluded.kdf_ops_limit, "
                                "kdf_mem_limit = excluded.kdf_mem_limit, kdf_salt = excluded.kdf_salt, "
                                "wrapped_key = excluded.wrapped_key",
                                statement);
        !status.ok()) {
        return status;
    }
    const bool bound = statement.bind_int64(1, recovery.kdf_algorithm) &&
                       statement.bind_int64(2, recovery.kdf_ops_limit) &&
                       statement.bind_int64(3, recovery.kdf_mem_limit) &&
                       statement.bind_blob(4, recovery.kdf_salt.data(), recovery.kdf_salt.size()) &&
                       statement.bind_blob(5, recovery.wrapped_key.data(), recovery.wrapped_key.size());
    if (!bound) {
        return Status(ErrorCode::Failed, "Could not prepare the recovery key for saving");
    }
    if (statement.step() != Statement::Step::Done) {
        return sqlite_error(statement.last_result(), "Could not save the recovery key");
    }
    return Status();
}

Status Database::delete_recovery() {
    if (db_ == nullptr) {
        return Status(ErrorCode::Invalid, "The vault file is not open");
    }
    return run(db_, "DELETE FROM recovery", "Could not remove the recovery key");
}

// ---------------------------------------------------------------------------------------------
// Transaction
// ---------------------------------------------------------------------------------------------

Transaction::~Transaction() { rollback(); }

Transaction::Transaction(Transaction&& other) noexcept : db_(std::exchange(other.db_, nullptr)) {}

Transaction& Transaction::operator=(Transaction&& other) noexcept {
    if (this != &other) {
        rollback();
        db_ = std::exchange(other.db_, nullptr);
    }
    return *this;
}

Status Transaction::begin(Database& database, Transaction& out) {
    out.rollback();
    if (database.db_ == nullptr) {
        return Status(ErrorCode::Invalid, "The vault file is not open");
    }
    // IMMEDIATE: take the write lock now, so a transaction can't fail halfway because another
    // program started writing in between.
    if (Status status = run(database.db_, "BEGIN IMMEDIATE", "Could not start a transaction"); !status.ok()) {
        return status;
    }
    out.db_ = database.db_;
    return Status();
}

Status Transaction::commit() {
    if (db_ == nullptr) {
        return Status(ErrorCode::Invalid, "No transaction is active");
    }
    Status status = run(db_, "COMMIT", "Could not save the changes");
    if (!status.ok()) {
        rollback();  // leave the file as it was before begin()
        return status;
    }
    db_ = nullptr;
    return Status();
}

void Transaction::rollback() {
    if (db_ != nullptr) {
        // SQLite may already have rolled back by itself after some errors (then it is back in
        // autocommit mode and a ROLLBACK would only fail).
        if (sqlite3_get_autocommit(db_) == 0) {
            static_cast<void>(run(db_, "ROLLBACK", "Could not undo the changes"));
        }
        db_ = nullptr;
    }
}

}  // namespace vault::core::storage
