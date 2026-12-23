#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/crypto.h"
#include "core/entry.h"
#include "core/history.h"
#include "core/password_generator.h"
#include "core/secret_bytes.h"
#include "core/settings.h"
#include "core/site_icon.h"
#include "core/storage.h"
#include "core/transfer.h"

// An open, unlocked vault (M16): the one object the app talks to for everything that is stored.
//
// It ties the lower layers together:
//   storage.h      the SQLite file (records, secrets, header)
//   crypto.h       Argon2id + XChaCha20-Poly1305 (the vault key, encrypting each body)
//   vault_file.h   encrypted bodies in and out of the tables
//   record_format  a credential, category, settings or preset <-> the bytes of a body
//
// What it holds while unlocked:
//   - the open database, with an exclusive lock on the file (see "One owner at a time");
//   - the vault key, in protected memory (crypto::SecureKey);
//   - everything decoded from the file except passwords: the categories and credentials (in
//     sidebar order and "My order"), the settings and the saved generator presets;
//   - for each credential and category, the random 16-byte record id it has in the file and its
//     stored position. The app only ever sees its own small numbers (Entry::id, Category::id);
//     the session translates.
//
// Passwords are NOT held. A loaded Entry has `password` empty and `has_password` telling whether
// one is stored. password_of() decrypts a single password into a SecretBytes, on request.
//
// Saving: every save_* / delete_* call is one transaction, written to disk before it returns
// (SQLite's synchronous=FULL). It either happens completely or not at all: on any error, the
// file and what data() shows are both left exactly as they were.
//
// One owner at a time: unlock() and create() take an exclusive lock on the file
// (storage::Database::lock_exclusively), held until lock(). A second session, in this VAULT or
// another one, is refused with ErrorCode::InUse. The lock is the operating system's, so it goes
// away by itself if VAULT crashes; there is no lock file that could be left behind.
//
// Errors never contain data: the messages are fixed texts (see session::Status).
//
// Use from one thread at a time (the UI thread).
namespace vault::core {

namespace session {

enum class ErrorCode {
    None,
    FileMissing,             // unlock(): there is no vault file at that path
    AlreadyExists,           // create(): something is already at that path
    WrongPasswordOrDamaged,  // the master password is wrong, or the file's key data is damaged.
                             // One code on purpose: VAULT can't tell them apart (and shouldn't say).
    Damaged,                 // the file isn't a VAULT file, or something in it is damaged
    NewerVersion,            // the file was made by a newer version of VAULT
    InUse,                   // another VAULT (or another session) has the file open
    NotUnlocked,             // the session is locked: unlock() or create() first
    AlreadyUnlocked,         // create()/unlock() on a session that is already open: lock() first
    NotFound,                // no credential or category with that id
    NoPassword,              // password_of(): that credential has no password
    NoRecoveryKey,           // recover(): this vault has no recovery key set up
    Invalid,                 // a bad argument: a value too long or not UTF-8, an empty master
                             // password, an id <= 0, a list that isn't the current one reordered
    OutOfMemory,             // not enough memory (e.g. for Argon2id)
    StorageFailed,           // the disk or the database failed (disk full, no permission, I/O)
    Failed,                  // anything else (a bug, libsodium not initialized, ...)
};

// The outcome of a session operation, in the style of storage::Status and crypto::Status.
// The message is for logs and developers: a fixed text, never a password, a key or any data.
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

}  // namespace session

// What delete_category() does with the credentials in that category.
enum class CategoryCredentials {
    KeepUncategorized,  // they stay, without a category (core::delete_category)
    Delete,             // they are deleted too, with their passwords (core::delete_category_and_entries)
};

class VaultSession {
public:
    // "At the end of the list", for the `new_position` arguments below.
    static constexpr std::size_t kAtEnd = std::numeric_limits<std::size_t>::max();

    VaultSession() = default;
    ~VaultSession();  // lock()
    // One session owns one open file and one key: no copies. Not movable either, so the address
    // the UI holds stays valid; keep it as a member (or in a std::unique_ptr).
    VaultSession(const VaultSession&) = delete;
    VaultSession& operator=(const VaultSession&) = delete;
    VaultSession(VaultSession&&) = delete;
    VaultSession& operator=(VaultSession&&) = delete;

    // True if something (a vault, or anything else) is at `path`: the UI's choice between the
    // first-run setup screen and the unlock screen.
    [[nodiscard]] static bool exists(const std::filesystem::path& path);

    // --- Opening and closing ---

    // Makes a new vault at `path` and leaves the session unlocked on it. Refused (AlreadyExists)
    // if anything is already there. Missing parent folders are created. The file gets: the key
    // header (a fresh vault key wrapped with Argon2id(`master_password`) at `cost`), the
    // settings record and one record per category (in the given order). On any failure nothing
    // is left behind. Category ids must be > 0 and unique (Invalid otherwise).
    // `master_password` is read in place; the caller wipes its own copy right after.
    [[nodiscard]] session::Status create(const std::filesystem::path& path, std::string_view master_password,
                                         const crypto::KdfCost& cost, const Settings& initial_settings,
                                         const std::vector<Category>& initial_categories);

    // Opens the vault at `path` with `master_password` and loads it: categories, credential
    // details (never passwords), settings (defaults if none are stored), presets. Errors:
    // FileMissing, InUse, WrongPasswordOrDamaged, Damaged (a record that doesn't decrypt or
    // decode, two records claiming one id, ...), NewerVersion, StorageFailed, OutOfMemory.
    // On failure the session stays locked and holds nothing.
    [[nodiscard]] session::Status unlock(const std::filesystem::path& path, std::string_view master_password);

    // "Forgot master password?" (R6): opens the vault at `path` with its recovery code instead
    // (`recovery_code`: the 32 canonical characters from recovery::parse_code), loads it exactly
    // like unlock(), then protects the vault key with `new_master_password` (Argon2id at `cost`,
    // a fresh salt) and saves that header, so from now on the new password opens the vault and
    // the old one doesn't. The recovery key itself stays valid.
    // Errors as for unlock(), plus NoRecoveryKey; WrongPasswordOrDamaged here means the code was
    // wrong. On any failure the session stays locked and the file is unchanged.
    // Strength rules for the new password (master_password.h) are the caller's.
    [[nodiscard]] session::Status recover(const std::filesystem::path& path, std::string_view recovery_code,
                                          std::string_view new_master_password, const crypto::KdfCost& cost);

    // Whether the vault at `path` has a recovery key, read without unlocking (the file's key
    // data isn't secret). False if there is no file, or it can't be read; for the unlock screen's
    // "Forgot master password?" only, never as a security decision.
    [[nodiscard]] static bool recovery_key_exists(const std::filesystem::path& path);

    // Wipes the vault key, overwrites and drops every decoded string held (titles, usernames,
    // websites, notes, tags, names), closes the file (releasing the exclusive lock). Safe to
    // call any number of times.
    //
    // Limits (C++ can't promise more): copies the caller made (e.g. Qt strings in the UI) are
    // the caller's to drop; a std::string that grew or shrank earlier may have left old bytes in
    // memory it already gave back. The database's own cache only ever saw ciphertext.
    void lock();

    [[nodiscard]] bool is_unlocked() const { return db_.is_open() && !key_.empty(); }
    // For checks and tests: whether the vault key is still in memory.
    [[nodiscard]] bool holds_key() const { return !key_.empty(); }
    [[nodiscard]] const std::filesystem::path& path() const { return path_; }

    // --- What is stored (empty while locked) ---

    // Categories in sidebar order; entries in "My order". Every entry has `password` empty.
    [[nodiscard]] const VaultData& data() const { return data_; }
    [[nodiscard]] const Settings& settings() const { return settings_; }
    // Saved generator rules, sorted by name (bytewise): presets have no stored order.
    [[nodiscard]] const std::vector<GeneratorPreset>& presets() const { return presets_; }

    [[nodiscard]] const Entry* find_credential(std::int64_t id) const;
    [[nodiscard]] const Category* find_category(std::int64_t id) const;
    // The next unused id (largest + 1, at least 1), for a new credential or category.
    [[nodiscard]] std::int64_t next_credential_id() const;
    [[nodiscard]] std::int64_t next_category_id() const;

    // --- Credentials ---

    // Adds or updates the credential `details.id` (must be > 0). An existing one keeps its place
    // in "My order"; a new one goes in at `new_position` (0 = top, as core::add_entry does; past
    // the end = last).
    //
    // The password:
    //   std::nullopt     keep whatever is stored (a new credential then has none);
    //   an empty view    delete the stored password: has_password becomes false;
    //   anything else    store (or replace) it: has_password becomes true.
    // `details.password` and `details.has_password` are ignored: the session decides
    // has_password from what it actually stores. The new password is read in place and encoded
    // straight into self-wiping memory; the caller wipes its own copy.
    // Invalid if a value is over the record format's caps or isn't valid UTF-8.
    [[nodiscard]] session::Status save_credential(const Entry& details,
                                                  std::optional<std::string_view> new_password,
                                                  std::size_t new_position = 0);
    // Deletes the credential and its password. NotFound if there is no such credential.
    [[nodiscard]] session::Status delete_credential(std::int64_t id);
    // Several at once, in ONE transaction: all of them or none.
    // save_credentials: the details of existing credentials (passwords untouched; each keeps its
    // place). delete_credentials: the credentials and their passwords.
    // NotFound if any id is unknown, Invalid if an id is listed twice (nothing changes then).
    [[nodiscard]] session::Status save_credentials(const std::vector<Entry>& details);
    [[nodiscard]] session::Status delete_credentials(const std::vector<std::int64_t>& ids);
    // Saves a new "My order": `ids` must be exactly the current credential ids, rearranged
    // (Invalid otherwise). Only credentials whose position changed are rewritten.
    [[nodiscard]] session::Status save_credential_order(const std::vector<std::int64_t>& ids);

    // Decrypts the password of credential `id` into `out` (its old contents wiped first; empty on
    // failure): the password's UTF-8 bytes, in memory that wipes itself. Keep `out` only as long
    // as needed (e.g. while copying to the clipboard). NotFound for an unknown id, NoPassword if
    // it has none, Damaged if it doesn't decrypt.
    [[nodiscard]] session::Status password_of(std::int64_t id, SecretBytes& out);

    // --- Activity and previous passwords (D1) ---
    //
    // Each credential's activity (core/history.h) is recorded by the saves above (what changed,
    // never a value) and by record_use. Its previous passwords are kept, encrypted, when a save
    // replaces a password and settings().keep_password_history is on (the newest
    // history::kMaxOldPasswords). Deleting a credential deletes both.

    // Newest first; empty if nothing is known.
    [[nodiscard]] const std::vector<history::Event>& history_of(std::int64_t id) const;
    // When each kept previous password was replaced, newest first (index 0 = the last one).
    [[nodiscard]] std::vector<std::int64_t> old_password_dates(std::int64_t id) const;
    // Decrypts previous password `index` (as old_password_dates lists them) into `out`, like
    // password_of. NotFound for an unknown id or index.
    [[nodiscard]] session::Status old_password_of(std::int64_t id, std::size_t index, SecretBytes& out);
    // A use (history::is_use): the credential's last-used time becomes `now` and the event is
    // added, in one transaction. Invalid for a kind that isn't a use.
    [[nodiscard]] session::Status record_use(std::int64_t id, history::EventKind kind, std::int64_t now);
    // Deletes the credential's activity and its previous passwords.
    [[nodiscard]] session::Status clear_history(std::int64_t id);
    // Deletes every credential's previous passwords (Settings: keep previous passwords off).
    // Deletes every kept previous password. save_settings does this when keep_password_history
    // is switched off.
    [[nodiscard]] session::Status clear_password_history();

    // --- Categories ---

    // Adds or updates the category `category.id` (must be > 0). An existing one keeps its place;
    // a new one goes in at `new_position` (default: last, as core::add_category does).
    // Name rules (validate_category_name) are the caller's to check; the session only refuses
    // what the record format can't store (Invalid).
    [[nodiscard]] session::Status save_category(const Category& category, std::size_t new_position = kAtEnd);
    // Deletes the category and, in the same transaction, either makes its credentials
    // uncategorized (rewriting them; their "updated" date stays, as in core::delete_category) or
    // deletes them with their passwords. If it was the default category for new credentials,
    // that setting is cleared too. NotFound if there is no such category.
    [[nodiscard]] session::Status delete_category(std::int64_t id, CategoryCredentials credentials);
    // Saves a new sidebar order: `ids` must be exactly the current category ids, rearranged.
    [[nodiscard]] session::Status save_category_order(const std::vector<std::int64_t>& ids);

    // --- Settings and presets ---

    // Stores sanitized(settings) (that is also what settings() then returns).
    [[nodiscard]] session::Status save_settings(const Settings& settings);
    // Replaces the whole set of saved generator rules with `presets`.
    [[nodiscard]] session::Status save_presets(const std::vector<GeneratorPreset>& presets);

    // --- Website icons (W2) ---

    // The icons kept in the vault, by host (site_icon::icon_host's form). An entry with an empty
    // png means "that site had no usable icon when last asked".
    [[nodiscard]] const std::map<std::string, site_icon::SiteIcon>& site_icons() const { return site_icons_; }
    // Adds or replaces the icon for icon.host. Invalid if the record format refuses it (a host
    // not in icon_host()'s form, a PNG that isn't one VAULT would keep).
    [[nodiscard]] session::Status save_site_icon(const site_icon::SiteIcon& icon);
    // W3: the banner pictures kept in the vault, by host, the same way.
    [[nodiscard]] const std::map<std::string, site_icon::SiteBanner>& site_banners() const { return site_banners_; }
    [[nodiscard]] session::Status save_site_banner(const site_icon::SiteBanner& banner);
    // Deletes every stored icon and banner.
    [[nodiscard]] session::Status delete_site_icons();
    // --- Master password ---

    // Checks `current` by unwrapping the vault key with it (WrongPasswordOrDamaged if wrong), then
    // wraps the same key with Argon2id(`next`) under a fresh salt at `cost` and writes the new
    // header in one transaction. The data itself isn't re-encrypted (it uses the vault key, which
    // doesn't change). The strength rules for `next` (master_password.h) are the caller's.
    // Both passwords are read in place; the caller wipes its copies.
    [[nodiscard]] session::Status change_master_password(std::string_view current, std::string_view next,
                                                         const crypto::KdfCost& cost);

    // --- Recovery key (R6, recovery_code.h) ---

    // Whether the open vault has one (false while locked).
    [[nodiscard]] bool has_recovery_key() const { return is_unlocked() && has_recovery_; }

    // Setting one up takes two steps, so the person can still back out after seeing the code:
    //
    // make_recovery_key: makes a new recovery code and wraps the vault key under it (Argon2id at
    //   `cost`), but only in memory: nothing is written yet, and an earlier recovery key keeps
    //   working. `master_password` must be the current one (WrongPasswordOrDamaged otherwise),
    //   so someone at an unlocked computer can't quietly add a second way in. `code_out` gets
    //   the 32 canonical characters, to show once (recovery::format_code); it is the caller's to
    //   wipe as soon as it is no longer shown. A second call replaces the pending one.
    // save_recovery_key: writes the pending one, replacing any earlier recovery key (whose code
    //   then stops working). NotFound if nothing is pending.
    // discard_recovery_key: drops the pending one (Cancel). lock() does too.
    [[nodiscard]] session::Status make_recovery_key(std::string_view master_password, const crypto::KdfCost& cost,
                                                    SecretBytes& code_out);
    [[nodiscard]] session::Status save_recovery_key();
    void discard_recovery_key();
    [[nodiscard]] bool recovery_key_pending() const { return pending_recovery_.has_value(); }
    // Removes the recovery key: its code stops working. Fine if there was none. `master_password`
    // must be the current one (WrongPasswordOrDamaged otherwise, and nothing changes), so it
    // is the vault's owner who decides, not just anyone at an unlocked PC.
    [[nodiscard]] session::Status remove_recovery_key(std::string_view master_password);

    // --- Backup and restore (B1) ---

    // Writes a copy of the open vault to `target` (a file the person chose; one already there is
    // replaced). The copy is the vault file itself: the same encryption, opened with the master
    // password (or recovery key) the vault has now. It is written to "<target>.part" first and
    // renamed only once it is complete and reads back correctly, so a failed backup never leaves
    // a file that looks like one. Settings::last_backup_at becomes `now` (in the copy too).
    [[nodiscard]] session::Status make_backup(const std::filesystem::path& target, std::int64_t now);

    // Where restore_backup() keeps the vault it replaced: "<name>-before-restore<ext>" next to it.
    [[nodiscard]] static std::filesystem::path before_restore_path(const std::filesystem::path& vault);
    // Removes the safety copy (before_restore_path) of `vault`; true if none is left. "Switch
    // back" is restore_backup(before_restore_path(vault), vault, ...): the two files swap places,
    // so switching twice comes back to where it started.
    [[nodiscard]] static bool discard_before_restore(const std::filesystem::path& vault);
    // Takes a backup off settings().backups (the file itself stays). Needs the vault unlocked.
    [[nodiscard]] session::Status forget_backup(std::string_view path);

    // --- Import and export (B2) ---

    struct ImportResult {
        std::vector<std::int64_t> credential_ids;  // what was added, for Undo
        std::vector<std::int64_t> category_ids;    // categories made for the file's folders
    };
    // Adds `items` (as read by transfer::read_import; duplicates the person chose to skip already
    // taken out) at the end of "My order", in ONE transaction: all of them or none. A folder
    // becomes the category of the same name (upper/lower case ignored), made if there is none.
    // The passwords are encrypted like any other; the caller wipes `items` afterwards.
    [[nodiscard]] session::Status import_items(const std::vector<transfer::ImportedItem>& items, std::int64_t now,
                                               ImportResult& result);
    // Undo for import_items: deletes those credentials (the ones still there) and those
    // categories if nothing is in them now.
    [[nodiscard]] session::Status undo_import(const ImportResult& imported);
    // Writes every credential, passwords included and NOT encrypted, to the CSV file `target`
    // (transfer::export_header / export_row), after checking `master_password`. Written as
    // `target`.part, then renamed. Each password is decrypted only while its line is written,
    // and the line is wiped. `exported`: how many credentials.
    [[nodiscard]] session::Status export_csv(const std::filesystem::path& target, std::string_view master_password,
                                             std::size_t& exported);

    // What opens the backup: its master password, or its recovery code plus a new master password
    // (Argon2id at cost) that the restored vault gets.
    struct RestoreSecret {
        std::string_view backup_password;
        std::string_view recovery_code;     // used instead of backup_password when not empty
        std::string_view new_master_password;
        crypto::KdfCost cost;
    };
    struct RestoreResult {
        std::size_t items = 0;               // credentials in the restored vault
        bool current_password_wrong = false;  // the current master password was wrong (not the backup's)
    };

    // Replaces the vault at `vault` with the backup at `backup`, then leaves this session unlocked
    // on the restored vault. Unlocked now: `vault` must be this session's file and
    // current_master_password its master password (WrongPasswordOrDamaged otherwise, and
    // nothing changes). Locked now (Unlock or Setup screen): no current password is asked for.
    // Steps: the backup is copied next to the vault ("<vault>.restore"; the backup file itself is
    // never changed) and opened with secret there; only if that works is the current vault (if
    // any) moved to before_restore_path() (replacing an older one) and the copy put in its place.
    // If anything fails after that, the old vault is put back. `result` says how many credentials
    // were restored, or (WrongPasswordOrDamaged) which password was wrong.
    [[nodiscard]] session::Status restore_backup(const std::filesystem::path& backup, const std::filesystem::path& vault,
                                                 std::string_view current_master_password, const RestoreSecret& secret,
                                                 RestoreResult& result);

private:
    // Where an item lives in the file: its random record id and its stored position.
    struct Slot {
        storage::RecordId record{};
        std::int64_t position = 0;
    };

    [[nodiscard]] session::Status require_unlocked() const;
    // unlock() and recover(): open, lock and load the file with `secret` (the master password or
    // the recovery code, by `use`).
    [[nodiscard]] session::Status open_with(const std::filesystem::path& path, std::string_view secret,
                                            crypto::KeyUse use);
    // Checks `master_password` against the stored header (as change_master_password does).
    [[nodiscard]] session::Status check_master_password(std::string_view master_password);
    // A record id not used by any record this session knows of.
    // `also_taken`: ids picked in this same save, not in the maps yet.
    [[nodiscard]] storage::RecordId fresh_record_id(const std::vector<storage::RecordId>& also_taken = {}) const;
    // Encrypts and stores one credential / category body (in an open transaction). The padded
    // plaintext body is wiped afterwards.
    [[nodiscard]] session::Status put_credential(const storage::RecordId& record, const Entry& entry,
                                                 std::int64_t position);
    [[nodiscard]] session::Status put_category(const storage::RecordId& record, const Category& category,
                                               std::int64_t position);
    [[nodiscard]] session::Status put_settings(const storage::RecordId& record, const Settings& settings);
    // Decodes every record into the members (unlock).
    [[nodiscard]] session::Status load(std::vector<storage::StoredRecord>& records);
    // Drops everything decoded, wiping the strings first.
    void clear_contents();

    // D1 helpers. Inside a transaction: delete_extras removes credential `id`'s activity and
    // previous passwords from the file; put_history stores its activity. After the commit,
    // forget_extras drops them from memory.
    [[nodiscard]] session::Status delete_extras(std::int64_t id);
    void forget_extras(std::int64_t id);
    [[nodiscard]] session::Status put_history(const storage::RecordId& record, std::int64_t id,
                                              const std::vector<history::Event>& events);
    struct OldPasswordSlot {
        storage::RecordId record{};
        std::int64_t retired_at = 0;
        std::int64_t sequence = 0;
    };
    // Inside a transaction: the password now stored for `credential_record` becomes credential
    // `id`'s newest previous password; the oldest past kMaxOldPasswords go. `kept`: the new list,
    // to use after the commit. `picked`: record ids already chosen in this save.
    [[nodiscard]] session::Status keep_old_password(std::int64_t id, const storage::RecordId& credential_record,
                                                    std::int64_t now, std::vector<storage::RecordId>& picked,
                                                    std::vector<OldPasswordSlot>& kept);

    storage::Database db_;
    crypto::SecureKey key_;
    std::filesystem::path path_;

    VaultData data_;
    Settings settings_;
    std::vector<GeneratorPreset> presets_;

    std::map<std::int64_t, Slot> credential_slots_;  // by Entry::id
    std::map<std::int64_t, Slot> category_slots_;    // by Category::id
    std::optional<storage::RecordId> settings_record_;
    std::vector<storage::RecordId> preset_records_;
    std::map<std::string, site_icon::SiteIcon> site_icons_;      // by host
    std::map<std::string, storage::RecordId> site_icon_records_;  // by host
    std::map<std::string, site_icon::SiteBanner> site_banners_;    // by host (W3)
    std::map<std::string, storage::RecordId> site_banner_records_; // by host
    struct HistorySlot {
        storage::RecordId record{};
        std::vector<history::Event> events;  // newest first
    };
    std::map<std::int64_t, HistorySlot> history_;                         // D1: by Entry::id
    std::map<std::int64_t, std::vector<OldPasswordSlot>> old_passwords_;  // D1: by Entry::id, newest first
    bool has_recovery_ = false;
    // A recovery key made but not saved yet (make_recovery_key). Its wrapped key is ciphertext:
    // nothing secret is kept here; the code itself was handed to the caller.
    struct PendingRecovery {
        crypto::KdfParams params;
        crypto::Bytes wrapped;
    };
    std::optional<PendingRecovery> pending_recovery_;
};

}  // namespace vault::core
