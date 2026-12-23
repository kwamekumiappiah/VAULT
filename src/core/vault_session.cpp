#include "core/vault_session.h"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <set>
#include <system_error>
#include <utility>

#include "core/password_generator.h"  // wipe_secret
#include "core/record_format.h"
#include "core/recovery_code.h"
#include "core/text_rules.h"
#include "core/vault_file.h"

namespace vault::core {

using session::ErrorCode;
using session::Status;

namespace {

// The time now, in Unix seconds (D1: when an activity event happened).
std::int64_t now_seconds() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

// ---------------------------------------------------------------------------------------------
// Errors. Every message is a fixed text saying what was being done, plus the lower layer's own
// fixed text in brackets (for developers). Neither ever contains data from the vault.
// ---------------------------------------------------------------------------------------------

Status from_storage(const storage::Status& status, const char* what) {
    ErrorCode code = ErrorCode::StorageFailed;
    switch (status.code()) {
    case storage::ErrorCode::None:
        return Status();
    case storage::ErrorCode::AlreadyExists:
        code = ErrorCode::AlreadyExists;
        break;
    case storage::ErrorCode::NotAVault:
    case storage::ErrorCode::Corrupt:
    case storage::ErrorCode::TooLarge:  // only ever read from a file: VAULT never writes one
        code = ErrorCode::Damaged;
        break;
    case storage::ErrorCode::NewerVersion:
        code = ErrorCode::NewerVersion;
        break;
    case storage::ErrorCode::Busy:  // another connection holds the file's lock
        code = ErrorCode::InUse;
        break;
    case storage::ErrorCode::NotFound:
        code = ErrorCode::NotFound;
        break;
    case storage::ErrorCode::Invalid:  // a bad argument to storage: a bug in VAULT
        code = ErrorCode::Failed;
        break;
    case storage::ErrorCode::CantOpen:
    case storage::ErrorCode::Failed:
        code = ErrorCode::StorageFailed;
        break;
    }
    return Status(code, std::string(what) + " (" + status.message() + ")");
}

// `bad_parameters`: what crypto's BadParameters means here. Read from the file, KDF settings out
// of bounds mean a damaged file; passed in by the caller (a KdfCost), a bad argument.
Status from_crypto(const crypto::Status& status, const char* what, ErrorCode bad_parameters = ErrorCode::Damaged) {
    ErrorCode code = ErrorCode::Failed;
    switch (status.code()) {
    case crypto::ErrorCode::None:
        return Status();
    case crypto::ErrorCode::BadParameters:
        code = bad_parameters;
        break;
    case crypto::ErrorCode::WrongPasswordOrDamaged:
        code = ErrorCode::WrongPasswordOrDamaged;
        break;
    case crypto::ErrorCode::Damaged:
        code = ErrorCode::Damaged;
        break;
    case crypto::ErrorCode::UnsupportedVersion:
        code = ErrorCode::NewerVersion;
        break;
    case crypto::ErrorCode::Invalid:
        code = ErrorCode::Invalid;
        break;
    case crypto::ErrorCode::OutOfMemory:
        code = ErrorCode::OutOfMemory;
        break;
    case crypto::ErrorCode::Storage:
        return from_storage(
            storage::Status(static_cast<storage::ErrorCode>(status.storage_code()), status.message()), what);
    case crypto::ErrorCode::Failed:
        code = ErrorCode::Failed;
        break;
    }
    return Status(code, std::string(what) + " (" + status.message() + ")");
}

Status not_unlocked() { return Status(ErrorCode::NotUnlocked, "The vault is locked"); }
Status damaged(const char* what) { return Status(ErrorCode::Damaged, what); }
Status invalid(const char* what) { return Status(ErrorCode::Invalid, what); }

// ---------------------------------------------------------------------------------------------
// Wiping decoded strings. wipe_secret overwrites a string's bytes with zeros (sodium_memzero,
// which the compiler can't skip) and then empties it. Titles and notes aren't passwords, but they
// are still private, so nothing decoded from the vault is simply dropped.
// ---------------------------------------------------------------------------------------------

void wipe_entry(Entry& entry) {
    wipe_secret(entry.title);
    wipe_secret(entry.subtitle);
    wipe_secret(entry.username);
    wipe_secret(entry.url);
    wipe_secret(entry.notes);
    for (std::string& tag : entry.tags) {
        wipe_secret(tag);
    }
    entry.tags.clear();
    entry.category_id.reset();
}

void wipe_category(Category& category) {
    wipe_secret(category.name);
    wipe_secret(category.icon);
}

void wipe_preset(GeneratorPreset& preset) {
    wipe_secret(preset.name);
    wipe_secret(preset.options.custom_symbols);
    wipe_secret(preset.options.exclude_chars);
    wipe_secret(preset.passphrase.separator);
    wipe_secret(preset.passphrase.symbol_set);
}

template <typename Item, typename Wipe>
void wipe_all(std::vector<Item>& items, Wipe wipe) {
    for (Item& item : items) {
        wipe(item);
    }
    items.clear();
    items.shrink_to_fit();  // give the (now zeroed) element storage back
}

// ---------------------------------------------------------------------------------------------
// Positions ("My order" and the sidebar order)
//
// Each credential and category body stores its position. Stored positions only have to rise
// along the list (gaps are fine: deleting an item rewrites nothing). Whenever the order really
// changes (a new item, a reorder), the list is renumbered 0, 1, 2, ... and only the items whose
// number changed are rewritten, all in one transaction.
// ---------------------------------------------------------------------------------------------

// True if `ids` is exactly the keys of `slots`, each once, in any order.
template <typename Slots>
bool is_rearrangement(const std::vector<std::int64_t>& ids, const Slots& slots) {
    if (ids.size() != slots.size()) {
        return false;
    }
    std::set<std::int64_t> seen;
    for (std::int64_t id : ids) {
        if (slots.count(id) == 0 || !seen.insert(id).second) {
            return false;
        }
    }
    return true;
}

// Writes the items of `order` (in their new order) whose stored position isn't their index.
// `inserted` (may be null) is a new item: it has no slot yet and is always written, under
// `inserted_record`. `put(record, item, position)` writes one body.
template <typename Item, typename Slots, typename Put>
Status write_positions(const std::vector<const Item*>& order, const Slots& slots, const Item* inserted,
                       const storage::RecordId& inserted_record, Put put) {
    for (std::size_t i = 0; i < order.size(); ++i) {
        const auto position = static_cast<std::int64_t>(i);
        if (order[i] == inserted) {
            if (Status status = put(inserted_record, *order[i], position); !status.ok()) {
                return status;
            }
            continue;
        }
        const auto& slot = slots.at(order[i]->id);
        if (slot.position != position) {
            if (Status status = put(slot.record, *order[i], position); !status.ok()) {
                return status;
            }
        }
    }
    return Status();
}

// The list in its current order, as pointers, with `inserted` (if any) placed at `at`.
template <typename Item>
std::vector<const Item*> pointers(const std::vector<Item>& items, const Item* inserted = nullptr, std::size_t at = 0) {
    std::vector<const Item*> order;
    order.reserve(items.size() + 1);
    for (const Item& item : items) {
        order.push_back(&item);
    }
    if (inserted != nullptr) {
        order.insert(order.begin() + static_cast<std::ptrdiff_t>(at), inserted);
    }
    return order;
}

// The list in the order of `ids` (already checked with is_rearrangement), as pointers.
template <typename Item>
std::vector<const Item*> pointers_in_order(const std::vector<Item>& items, const std::vector<std::int64_t>& ids) {
    std::map<std::int64_t, const Item*> by_id;
    for (const Item& item : items) {
        by_id[item.id] = &item;
    }
    std::vector<const Item*> order;
    order.reserve(ids.size());
    for (std::int64_t id : ids) {
        order.push_back(by_id.at(id));
    }
    return order;
}

// After a commit: the items rearranged into the order of `ids` (moved, not copied).
template <typename Item>
void rearrange(std::vector<Item>& items, const std::vector<std::int64_t>& ids) {
    std::map<std::int64_t, std::size_t> index;
    for (std::size_t i = 0; i < items.size(); ++i) {
        index[items[i].id] = i;
    }
    std::vector<Item> arranged;
    arranged.reserve(items.size());
    for (std::int64_t id : ids) {
        arranged.push_back(std::move(items[index.at(id)]));
    }
    items = std::move(arranged);
}

// After a commit: every slot's position is its item's index (what write_positions stored).
template <typename Item, typename Slots>
void renumber(const std::vector<Item>& items, Slots& slots) {
    for (std::size_t i = 0; i < items.size(); ++i) {
        slots.at(items[i].id).position = static_cast<std::int64_t>(i);
    }
}

template <typename Item>
Item* find_by_id(std::vector<Item>& items, std::int64_t id) {
    const auto it = std::find_if(items.begin(), items.end(), [id](const Item& item) { return item.id == id; });
    return it == items.end() ? nullptr : &*it;
}

template <typename Item>
std::int64_t next_free_id(const std::vector<Item>& items) {
    std::int64_t next = 1;
    for (const Item& item : items) {
        next = std::max(next, item.id + 1);
    }
    return next;
}

// Removes a file VAULT just made (create() failing halfway), with SQLite's journal next to it.
void remove_new_vault(const std::filesystem::path& path) {
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
    std::filesystem::path journal = path;
    journal += "-journal";
    std::filesystem::remove(journal, ignored);
}

}  // namespace

// ---------------------------------------------------------------------------------------------
// Opening and closing
// ---------------------------------------------------------------------------------------------

VaultSession::~VaultSession() { lock(); }

bool VaultSession::exists(const std::filesystem::path& path) {
    std::error_code error;
    // symlink_status: a link counts as "something there" (VAULT never follows one). If the
    // status can't even be read (no permission), also say "something there": the unlock screen
    // then reports the real error, instead of offering to set up a new vault over it.
    return std::filesystem::symlink_status(path, error).type() != std::filesystem::file_type::not_found;
}

Status VaultSession::create(const std::filesystem::path& path, std::string_view master_password,
                            const crypto::KdfCost& cost, const Settings& initial_settings,
                            const std::vector<Category>& initial_categories) {
    if (db_.is_open() || !key_.empty()) {
        return Status(ErrorCode::AlreadyUnlocked, "A vault is already open in this session");
    }
    std::set<std::int64_t> ids;
    for (const Category& category : initial_categories) {
        if (category.id <= 0 || !ids.insert(category.id).second) {
            return invalid("Category ids must be positive and unique");
        }
    }
    if (exists(path)) {  // checked again, for real, when the file is made
        return Status(ErrorCode::AlreadyExists, "Something already exists at the new vault's path");
    }
    if (path.has_parent_path()) {
        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);
        if (error) {
            return Status(ErrorCode::StorageFailed, "Could not create the vault's folder");
        }
    }

    // The key first: Argon2id can take a moment or run out of memory, and until it has worked
    // there is no reason to put anything on disk.
    crypto::KdfParams params;
    crypto::Bytes wrapped;
    crypto::SecureKey key;
    if (crypto::Status status = crypto::create_vault_key(master_password, cost, params, wrapped, key); !status.ok()) {
        return from_crypto(status, "Could not create the vault key", ErrorCode::Invalid);
    }
    storage::Database db;
    if (storage::Status status = storage::Database::create(path, db); !status.ok()) {
        return from_storage(status, "Could not create the vault file");
    }

    // From here on the file is ours: if anything fails, lock() wipes what was set up and the
    // half-made file is removed.
    db_ = std::move(db);
    key_ = std::move(key);
    path_ = path;
    const Status status = [&]() -> Status {
        if (Status locked = from_storage(db_.lock_exclusively(), "Could not lock the vault file"); !locked.ok()) {
            return locked;
        }
        storage::Transaction transaction;
        if (storage::Status begun = storage::Transaction::begin(db_, transaction); !begun.ok()) {
            return from_storage(begun, "Could not start saving");
        }
        if (crypto::Status header = vault_file::write_key_header(db_, params, wrapped); !header.ok()) {
            return from_crypto(header, "Could not save the vault key");
        }
        const storage::RecordId settings_record = fresh_record_id();
        const Settings clean = sanitized(initial_settings);
        if (Status saved = put_settings(settings_record, clean); !saved.ok()) {
            return saved;
        }
        settings_record_ = settings_record;
        settings_ = clean;
        for (std::size_t i = 0; i < initial_categories.size(); ++i) {
            const auto position = static_cast<std::int64_t>(i);
            const storage::RecordId record = fresh_record_id();
            if (Status saved = put_category(record, initial_categories[i], position); !saved.ok()) {
                return saved;
            }
            category_slots_[initial_categories[i].id] = Slot{record, position};
        }
        return from_storage(transaction.commit(), "Could not save the new vault");
    }();
    if (!status.ok()) {
        lock();
        remove_new_vault(path);
        return status;
    }
    data_.categories = initial_categories;
    return Status();
}

Status VaultSession::unlock(const std::filesystem::path& path, std::string_view master_password) {
    return open_with(path, master_password, crypto::KeyUse::Master);
}

Status VaultSession::recover(const std::filesystem::path& path, std::string_view recovery_code,
                             std::string_view new_master_password, const crypto::KdfCost& cost) {
    if (new_master_password.empty()) {  // checked first: no point running Argon2id for nothing
        return invalid("The new master password is empty");
    }
    if (Status status = open_with(path, recovery_code, crypto::KeyUse::Recovery); !status.ok()) {
        return status;
    }
    // The vault is open with the recovery code. Now the new master password: wrap the same vault
    // key under it and save the header. Until that is committed the old password still works, so
    // on any failure the session locks again and nothing has changed.
    const Status status = [&]() -> Status {
        crypto::KdfParams params;
        crypto::Bytes wrapped;
        if (crypto::Status rewrapped = crypto::rewrap_vault_key(key_, new_master_password, cost, params, wrapped);
            !rewrapped.ok()) {
            return from_crypto(rewrapped, "Could not protect the vault key with the new master password",
                               ErrorCode::Invalid);
        }
        storage::Transaction transaction;
        if (storage::Status begun = storage::Transaction::begin(db_, transaction); !begun.ok()) {
            return from_storage(begun, "Could not start saving");
        }
        if (crypto::Status header = vault_file::write_key_header(db_, params, wrapped); !header.ok()) {
            return from_crypto(header, "Could not save the new master password");
        }
        return from_storage(transaction.commit(), "Could not save the new master password");
    }();
    if (!status.ok()) {
        lock();
    }
    return status;
}

bool VaultSession::recovery_key_exists(const std::filesystem::path& path) {
    if (!exists(path)) {
        return false;
    }
    storage::Database db;
    if (!storage::Database::open(path, db).ok()) {
        return false;
    }
    bool present = false;
    crypto::KdfParams params;
    crypto::Bytes wrapped;
    return vault_file::read_recovery(db, present, params, wrapped).ok() && present;
}

Status VaultSession::open_with(const std::filesystem::path& path, std::string_view secret, crypto::KeyUse use) {
    if (db_.is_open() || !key_.empty()) {
        return Status(ErrorCode::AlreadyUnlocked, "A vault is already open in this session");
    }
    if (!exists(path)) {
        return Status(ErrorCode::FileMissing, "There is no vault file at that path");
    }
    storage::Database db;
    if (storage::Status status = storage::Database::open(path, db); !status.ok()) {
        if (status.code() == storage::ErrorCode::CantOpen && !exists(path)) {
            return Status(ErrorCode::FileMissing, "There is no vault file at that path");
        }
        return from_storage(status, "Could not open the vault file");
    }
    // The lock before the slow part (Argon2id), so a second VAULT is turned away at once.
    if (storage::Status status = db.lock_exclusively(); !status.ok()) {
        return from_storage(status, "Could not lock the vault file");
    }
    // Both wraps are read every time: the master one must be there (a vault without it is
    // damaged), and has_recovery_key() should be right whichever way the vault was opened.
    crypto::KdfParams params;
    crypto::Bytes wrapped;
    if (crypto::Status status = vault_file::read_key_header(db, params, wrapped); !status.ok()) {
        return from_crypto(status, "Could not read the vault's key settings");
    }
    bool has_recovery = false;
    crypto::KdfParams recovery_params;
    crypto::Bytes recovery_wrapped;
    if (crypto::Status status = vault_file::read_recovery(db, has_recovery, recovery_params, recovery_wrapped);
        !status.ok()) {
        // A damaged recovery row must never stop the master password from working: it then just
        // counts as "no recovery key" (Settings offers to set up a new one, which replaces it).
        if (use == crypto::KeyUse::Recovery) {
            return from_crypto(status, "Could not read the vault's recovery key");
        }
        has_recovery = false;
    }
    crypto::SecureKey key;
    if (use == crypto::KeyUse::Recovery) {
        if (!has_recovery) {
            return Status(ErrorCode::NoRecoveryKey, "This vault has no recovery key");
        }
        if (crypto::Status status =
                crypto::unlock_vault_key(secret, recovery_params, recovery_wrapped, key, crypto::KeyUse::Recovery);
            !status.ok()) {
            return from_crypto(status, "The recovery key was not accepted");
        }
    } else if (crypto::Status status = crypto::unlock_vault_key(secret, params, wrapped, key); !status.ok()) {
        return from_crypto(status, "Could not unlock the vault");
    }
    std::vector<storage::StoredRecord> records;
    if (crypto::Status status = vault_file::load_records(db, key, records); !status.ok()) {
        return from_crypto(status, "Could not read the vault's records");
    }

    db_ = std::move(db);
    key_ = std::move(key);
    path_ = path;
    has_recovery_ = has_recovery;
    const Status status = load(records);
    for (storage::StoredRecord& record : records) {
        wipe_bytes(record.body);  // the decrypted bodies: everything in them is now decoded
    }
    if (!status.ok()) {
        lock();
        return status;
    }
    return Status();
}

Status VaultSession::load(std::vector<storage::StoredRecord>& records) {
    std::optional<Settings> settings;
    for (const storage::StoredRecord& stored : records) {
        const std::optional<record::Kind> kind = record::kind_of(stored.body);
        if (!kind) {
            return damaged("A record in the vault file is damaged");
        }
        switch (*kind) {
        case record::Kind::Credential: {
            std::optional<record::CredentialRecord> decoded = record::decode_credential(stored.body);
            if (!decoded || decoded->entry.id <= 0 || credential_slots_.count(decoded->entry.id) != 0) {
                if (decoded) {
                    wipe_entry(decoded->entry);
                }
                return damaged("A credential in the vault file is damaged");
            }
            credential_slots_[decoded->entry.id] = Slot{stored.id, decoded->position};
            data_.entries.push_back(std::move(decoded->entry));
            break;
        }
        case record::Kind::Category: {
            std::optional<record::CategoryRecord> decoded = record::decode_category(stored.body);
            if (!decoded || decoded->category.id <= 0 || category_slots_.count(decoded->category.id) != 0) {
                if (decoded) {
                    wipe_category(decoded->category);
                }
                return damaged("A category in the vault file is damaged");
            }
            category_slots_[decoded->category.id] = Slot{stored.id, decoded->position};
            data_.categories.push_back(std::move(decoded->category));
            break;
        }
        case record::Kind::Settings: {
            if (settings_record_) {
                return damaged("The vault file has more than one settings record");
            }
            settings = record::decode_settings(stored.body);
            if (!settings) {
                return damaged("The settings in the vault file are damaged");
            }
            settings_record_ = stored.id;
            break;
        }
        case record::Kind::GeneratorPreset: {
            std::optional<GeneratorPreset> decoded = record::decode_generator_preset(stored.body);
            if (!decoded) {
                return damaged("A generator rule in the vault file is damaged");
            }
            preset_records_.push_back(stored.id);
            presets_.push_back(std::move(*decoded));
            break;
        }
        case record::Kind::SiteIcon: {
            std::optional<site_icon::SiteIcon> decoded = record::decode_site_icon(stored.body);
            if (!decoded || site_icons_.count(decoded->host) != 0) {
                return damaged("A website icon in the vault file is damaged");
            }
            site_icon_records_[decoded->host] = stored.id;
            const std::string host = decoded->host;
            site_icons_[host] = std::move(*decoded);
            break;
        }
        case record::Kind::SiteBanner: {
            std::optional<site_icon::SiteBanner> decoded = record::decode_site_banner(stored.body);
            if (!decoded || site_banners_.count(decoded->host) != 0) {
                return damaged("A website banner in the vault file is damaged");
            }
            site_banner_records_[decoded->host] = stored.id;
            const std::string host = decoded->host;
            site_banners_[host] = std::move(*decoded);
            break;
        }
        case record::Kind::History: {
            std::optional<record::HistoryRecord> decoded = record::decode_history(stored.body);
            if (!decoded || history_.count(decoded->credential_id) != 0) {
                return damaged("A credential's activity in the vault file is damaged");
            }
            history_[decoded->credential_id] = HistorySlot{stored.id, std::move(decoded->events)};
            break;
        }
        case record::Kind::OldPassword: {
            const std::optional<record::OldPasswordRecord> decoded = record::decode_old_password(stored.body);
            if (!decoded) {
                return damaged("A previous password in the vault file is damaged");
            }
            old_passwords_[decoded->credential_id].push_back(
                OldPasswordSlot{stored.id, decoded->retired_at, decoded->sequence});
            break;
        }
        case record::Kind::Password:  // passwords belong in the secrets table, never here
            return damaged("A record in the vault file is damaged");
        }
    }
    for (auto& [id, kept] : old_passwords_) {  // newest first
        std::sort(kept.begin(), kept.end(), [](const OldPasswordSlot& a, const OldPasswordSlot& b) {
            return a.sequence > b.sequence;
        });
    }

    // The stored order. Records come out of the database in random-id order; the positions
    // inside the bodies give the real one (ties, which VAULT never writes, by id).
    std::sort(data_.entries.begin(), data_.entries.end(), [this](const Entry& a, const Entry& b) {
        const std::int64_t pa = credential_slots_.at(a.id).position;
        const std::int64_t pb = credential_slots_.at(b.id).position;
        return pa != pb ? pa < pb : a.id < b.id;
    });
    std::sort(data_.categories.begin(), data_.categories.end(), [this](const Category& a, const Category& b) {
        const std::int64_t pa = category_slots_.at(a.id).position;
        const std::int64_t pb = category_slots_.at(b.id).position;
        return pa != pb ? pa < pb : a.id < b.id;
    });
    std::stable_sort(presets_.begin(), presets_.end(),
                     [](const GeneratorPreset& a, const GeneratorPreset& b) { return a.name < b.name; });

    settings_ = settings ? *settings : Settings{};  // decode_settings already sanitized it

    // A link to a category that no longer exists (e.g. VAULT stopped between deleting a category
    // and saving its credentials) reads as "no category", so the app never sees a dangling id.
    // The file is corrected the next time that credential or the settings are saved.
    for (Entry& entry : data_.entries) {
        if (entry.category_id && category_slots_.count(*entry.category_id) == 0) {
            entry.category_id.reset();
        }
    }
    if (settings_.default_category && category_slots_.count(*settings_.default_category) == 0) {
        settings_.default_category.reset();
    }
    return Status();
}

void VaultSession::lock() {
    key_.wipe();
    clear_contents();
    db_.close();  // releases the exclusive lock
    path_.clear();
}

void VaultSession::clear_contents() {
    wipe_all(data_.entries, wipe_entry);
    wipe_all(data_.categories, wipe_category);
    wipe_all(presets_, wipe_preset);
    wipe_secret(settings_.generator_preset);
    settings_ = Settings{};
    credential_slots_.clear();
    category_slots_.clear();
    settings_record_.reset();
    preset_records_.clear();
    // Which sites the vault holds is private too: wipe the names and images, not just forget them.
    // (The map's own copies of the names, its keys, can't be wiped in place; they are freed.)
    for (auto& [host, icon] : site_icons_) {
        wipe_secret(icon.host);
        wipe_bytes(icon.png);
    }
    site_icons_.clear();
    site_icon_records_.clear();
    for (auto& [host, banner] : site_banners_) {
        wipe_secret(banner.host);
        wipe_bytes(banner.jpeg);
    }
    site_banners_.clear();
    site_banner_records_.clear();
    history_.clear();        // only kinds and times: nothing to wipe
    old_passwords_.clear();  // only record ids and times; the passwords stay encrypted in the file
    has_recovery_ = false;
    pending_recovery_.reset();
}

// ---------------------------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------------------------

Status VaultSession::require_unlocked() const { return is_unlocked() ? Status() : not_unlocked(); }

storage::RecordId VaultSession::fresh_record_id(const std::vector<storage::RecordId>& also_taken) const {
    // 16 random bytes collide with probability ~2^-128 per pair: in practice never. Checking
    // anyway costs nothing, and an upsert onto another record's id would silently overwrite it.
    for (;;) {
        const storage::RecordId id = storage::new_record_id();
        bool taken = settings_record_ == id ||
                     std::find(preset_records_.begin(), preset_records_.end(), id) != preset_records_.end() ||
                     std::find(also_taken.begin(), also_taken.end(), id) != also_taken.end();
        for (const auto& [app_id, slot] : history_) {
            taken = taken || slot.record == id;
        }
        for (const auto& [app_id, kept] : old_passwords_) {
            for (const OldPasswordSlot& old : kept) {
                taken = taken || old.record == id;
            }
        }
        for (const auto& [app_id, slot] : credential_slots_) {
            taken = taken || slot.record == id;
        }
        for (const auto& [app_id, slot] : category_slots_) {
            taken = taken || slot.record == id;
        }
        for (const auto& [host, record] : site_icon_records_) {
            taken = taken || record == id;
        }
        for (const auto& [host, record] : site_banner_records_) {
            taken = taken || record == id;
        }
        if (!taken) {
            return id;
        }
    }
}

Status VaultSession::put_credential(const storage::RecordId& record, const Entry& entry, std::int64_t position) {
    std::optional<storage::Bytes> body = record::encode_credential(entry, position);
    if (!body) {
        return invalid("A credential has a value that is too long or isn't valid text");
    }
    const crypto::Status status = vault_file::put_record(db_, key_, record, *body);
    wipe_bytes(*body);
    return from_crypto(status, "Could not save a credential");
}

Status VaultSession::put_category(const storage::RecordId& record, const Category& category, std::int64_t position) {
    std::optional<storage::Bytes> body = record::encode_category(category, position);
    if (!body) {
        return invalid("A category has a value that is too long or isn't valid text");
    }
    const crypto::Status status = vault_file::put_record(db_, key_, record, *body);
    wipe_bytes(*body);
    return from_crypto(status, "Could not save a category");
}

Status VaultSession::put_settings(const storage::RecordId& record, const Settings& settings) {
    std::optional<storage::Bytes> body = record::encode_settings(settings);
    if (!body) {
        return invalid("A setting is out of range");
    }
    const crypto::Status status = vault_file::put_record(db_, key_, record, *body);
    wipe_bytes(*body);
    return from_crypto(status, "Could not save the settings");
}

const Entry* VaultSession::find_credential(std::int64_t id) const {
    const auto it = std::find_if(data_.entries.begin(), data_.entries.end(),
                                 [id](const Entry& entry) { return entry.id == id; });
    return it == data_.entries.end() ? nullptr : &*it;
}

const Category* VaultSession::find_category(std::int64_t id) const {
    const auto it = std::find_if(data_.categories.begin(), data_.categories.end(),
                                 [id](const Category& category) { return category.id == id; });
    return it == data_.categories.end() ? nullptr : &*it;
}

std::int64_t VaultSession::next_credential_id() const { return next_free_id(data_.entries); }
std::int64_t VaultSession::next_category_id() const { return next_free_id(data_.categories); }

// ---------------------------------------------------------------------------------------------
// Credentials
// ---------------------------------------------------------------------------------------------

Status VaultSession::save_credential(const Entry& details, std::optional<std::string_view> new_password,
                                     std::size_t new_position) {
    if (Status status = require_unlocked(); !status.ok()) {
        return status;
    }
    if (details.id <= 0) {
        return invalid("A credential id must be positive");
    }
    const auto found = credential_slots_.find(details.id);
    const bool is_new = found == credential_slots_.end();
    const bool set_password = new_password && !new_password->empty();
    const bool clear_password = new_password && new_password->empty();

    // The password's body first: if it can't be stored, nothing at all is changed.
    std::optional<SecretBytes> secret_body;
    if (set_password) {
        secret_body = record::encode_password(*new_password);
        if (!secret_body) {
            return invalid("The password is too long or isn't valid text");
        }
    }

    // What is stored: the details without any password text, and has_password as it will be.
    // (`details` may even be an element of data_ itself: it is only read until the commit.)
    Entry stored = details;
    if (set_password || clear_password) {
        stored.has_password = set_password;
    } else {
        stored.has_password = !is_new && find_credential(details.id)->has_password;
    }

    // D1: what this save changed, for the credential's activity, and whether the password it
    // replaces is kept as a previous one.
    const std::int64_t now = now_seconds();
    const Entry* before = is_new ? nullptr : find_credential(details.id);
    std::vector<history::Event> log;
    bool log_changed = false;
    if (before != nullptr) {
        const history::PasswordChange change = set_password     ? history::PasswordChange::Set
                                               : clear_password ? history::PasswordChange::Removed
                                                                : history::PasswordChange::Kept;
        const std::vector<history::Event> events = history::events_for_save(*before, stored, change, now);
        if (!events.empty()) {
            log = history_of(details.id);
            history::add(log, events);
            log_changed = true;
        }
    }
    const bool keep_old = set_password && before != nullptr && before->has_password && settings_.keep_password_history;

    storage::Transaction transaction;
    if (storage::Status status = storage::Transaction::begin(db_, transaction); !status.ok()) {
        wipe_entry(stored);
        return from_storage(status, "Could not start saving");
    }
    Slot slot;
    std::size_t at = 0;
    Status status;
    if (!is_new) {
        slot = found->second;  // same record, same place
        status = put_credential(slot.record, stored, slot.position);
    } else {
        // A new credential goes in at `at`; everything below it moves down one place.
        slot.record = fresh_record_id();
        at = std::min(new_position, data_.entries.size());
        status = write_positions(pointers(data_.entries, &stored, at), credential_slots_, &stored, slot.record,
                                 [this](const storage::RecordId& record, const Entry& entry, std::int64_t position) {
                                     return put_credential(record, entry, position);
                                 });
    }
    std::vector<storage::RecordId> picked{slot.record};
    std::vector<OldPasswordSlot> kept;
    if (status.ok() && keep_old) {  // before the new password replaces it
        status = keep_old_password(details.id, slot.record, now, picked, kept);
    }
    if (status.ok() && set_password) {
        status = from_crypto(vault_file::put_secret(db_, key_, slot.record, *secret_body), "Could not save a password");
    }
    if (status.ok() && clear_password) {
        const storage::Status deleted = db_.delete_secret(slot.record);
        if (!deleted.ok() && deleted.code() != storage::ErrorCode::NotFound) {  // none stored: fine
            status = from_storage(deleted, "Could not delete a password");
        }
    }
    storage::RecordId history_record{};
    if (status.ok() && log_changed) {
        const auto found_log = history_.find(details.id);
        history_record = found_log != history_.end() ? found_log->second.record : fresh_record_id(picked);
        status = put_history(history_record, details.id, log);
    }
    if (status.ok() && is_new) {
        status = delete_extras(details.id);  // left by an earlier credential with this id, if any
    }
    if (status.ok()) {
        status = from_storage(transaction.commit(), "Could not save the changes");
    }
    if (!status.ok()) {
        wipe_entry(stored);
        return status;  // `transaction` rolls back if it wasn't committed
    }
    if (is_new) {
        forget_extras(details.id);
    }
    if (log_changed) {
        history_[details.id] = HistorySlot{history_record, std::move(log)};
    }
    if (keep_old) {
        old_passwords_[details.id] = std::move(kept);
    }

    // Saved: now what data() shows.
    if (!is_new) {
        Entry* current = find_by_id(data_.entries, details.id);
        wipe_entry(*current);
        *current = std::move(stored);
    } else {
        credential_slots_[stored.id] = slot;
        data_.entries.insert(data_.entries.begin() + static_cast<std::ptrdiff_t>(at), std::move(stored));
        renumber(data_.entries, credential_slots_);
    }
    return Status();
}

Status VaultSession::delete_credential(std::int64_t id) {
    if (Status status = require_unlocked(); !status.ok()) {
        return status;
    }
    const auto found = credential_slots_.find(id);
    if (found == credential_slots_.end()) {
        return Status(ErrorCode::NotFound, "No credential has that id");
    }
    storage::Transaction transaction;
    if (storage::Status status = storage::Transaction::begin(db_, transaction); !status.ok()) {
        return from_storage(status, "Could not start saving");
    }
    // The foreign key (ON DELETE CASCADE) deletes the password with it; secure_delete overwrites
    // both in the file.
    if (storage::Status status = db_.delete_record(found->second.record); !status.ok()) {
        return from_storage(status, "Could not delete a credential");
    }
    if (Status status = delete_extras(id); !status.ok()) {  // its activity and previous passwords
        return status;
    }
    if (Status status = from_storage(transaction.commit(), "Could not save the changes"); !status.ok()) {
        return status;
    }
    forget_extras(id);
    credential_slots_.erase(found);
    const auto it = std::find_if(data_.entries.begin(), data_.entries.end(),
                                 [id](const Entry& entry) { return entry.id == id; });
    wipe_entry(*it);
    data_.entries.erase(it);  // the others keep their stored positions (gaps are fine)
    return Status();
}

namespace {

template <class T, class Id>
bool has_duplicates(const std::vector<T>& items, Id id_of) {
    std::vector<std::int64_t> ids;
    for (const T& item : items) {
        ids.push_back(id_of(item));
    }
    std::sort(ids.begin(), ids.end());
    return std::adjacent_find(ids.begin(), ids.end()) != ids.end();
}

}  // namespace

Status VaultSession::save_credentials(const std::vector<Entry>& details) {
    if (Status status = require_unlocked(); !status.ok()) {
        return status;
    }
    if (has_duplicates(details, [](const Entry& e) { return e.id; })) {
        return invalid("A credential is listed twice");
    }
    for (const Entry& entry : details) {
        if (credential_slots_.find(entry.id) == credential_slots_.end()) {
            return Status(ErrorCode::NotFound, "No credential has that id");
        }
    }
    // What is stored: the details, with has_password as it is now (passwords aren't touched).
    std::vector<Entry> stored = details;
    for (Entry& entry : stored) {
        entry.has_password = find_credential(entry.id)->has_password;
    }
    auto wipe_all = [&stored] {
        for (Entry& entry : stored) {
            wipe_entry(entry);
        }
    };
    storage::Transaction transaction;
    if (storage::Status status = storage::Transaction::begin(db_, transaction); !status.ok()) {
        wipe_all();
        return from_storage(status, "Could not start saving");
    }
    Status status;
    const std::int64_t now = now_seconds();
    std::map<std::int64_t, HistorySlot> logs;  // D1: the activity of those that changed
    std::vector<storage::RecordId> picked;
    for (const Entry& entry : stored) {
        const Slot& slot = credential_slots_.at(entry.id);
        status = put_credential(slot.record, entry, slot.position);
        if (!status.ok()) {
            break;
        }
        const std::vector<history::Event> events =
            history::events_for_save(*find_credential(entry.id), entry, history::PasswordChange::Kept, now);
        if (events.empty()) {
            continue;
        }
        HistorySlot log;
        const auto found_log = history_.find(entry.id);
        if (found_log != history_.end()) {
            log = found_log->second;
        } else {
            log.record = fresh_record_id(picked);
            picked.push_back(log.record);
        }
        history::add(log.events, events);
        status = put_history(log.record, entry.id, log.events);
        if (!status.ok()) {
            break;
        }
        logs[entry.id] = std::move(log);
    }
    if (status.ok()) {
        status = from_storage(transaction.commit(), "Could not save the changes");
    }
    if (!status.ok()) {
        wipe_all();
        return status;  // rolled back: nothing changed
    }
    for (auto& [id, log] : logs) {
        history_[id] = std::move(log);
    }
    for (Entry& entry : stored) {
        Entry* current = find_by_id(data_.entries, entry.id);
        wipe_entry(*current);
        *current = std::move(entry);
    }
    return Status();
}

Status VaultSession::delete_credentials(const std::vector<std::int64_t>& ids) {
    if (Status status = require_unlocked(); !status.ok()) {
        return status;
    }
    if (has_duplicates(ids, [](std::int64_t id) { return id; })) {
        return invalid("A credential is listed twice");
    }
    for (const std::int64_t id : ids) {
        if (credential_slots_.find(id) == credential_slots_.end()) {
            return Status(ErrorCode::NotFound, "No credential has that id");
        }
    }
    storage::Transaction transaction;
    if (storage::Status status = storage::Transaction::begin(db_, transaction); !status.ok()) {
        return from_storage(status, "Could not start saving");
    }
    for (const std::int64_t id : ids) {
        if (storage::Status status = db_.delete_record(credential_slots_.at(id).record); !status.ok()) {
            return from_storage(status, "Could not delete a credential");  // rolled back
        }
        if (Status status = delete_extras(id); !status.ok()) {
            return status;  // rolled back
        }
    }
    if (Status status = from_storage(transaction.commit(), "Could not save the changes"); !status.ok()) {
        return status;
    }
    for (const std::int64_t id : ids) {
        forget_extras(id);
        credential_slots_.erase(id);
        const auto it = std::find_if(data_.entries.begin(), data_.entries.end(),
                                     [id](const Entry& entry) { return entry.id == id; });
        wipe_entry(*it);
        data_.entries.erase(it);
    }
    return Status();
}

Status VaultSession::save_credential_order(const std::vector<std::int64_t>& ids) {
    if (Status status = require_unlocked(); !status.ok()) {
        return status;
    }
    if (!is_rearrangement(ids, credential_slots_)) {
        return invalid("The new order must list every credential exactly once");
    }
    storage::Transaction transaction;
    if (storage::Status status = storage::Transaction::begin(db_, transaction); !status.ok()) {
        return from_storage(status, "Could not start saving");
    }
    const storage::RecordId none{};
    Status status = write_positions(pointers_in_order(data_.entries, ids), credential_slots_,
                                    static_cast<const Entry*>(nullptr), none,
                                    [this](const storage::RecordId& record, const Entry& entry, std::int64_t position) {
                                        return put_credential(record, entry, position);
                                    });
    if (status.ok()) {
        status = from_storage(transaction.commit(), "Could not save the new order");
    }
    if (!status.ok()) {
        return status;
    }
    rearrange(data_.entries, ids);
    renumber(data_.entries, credential_slots_);
    return Status();
}

Status VaultSession::password_of(std::int64_t id, SecretBytes& out) {
    out.clear();
    if (Status status = require_unlocked(); !status.ok()) {
        return status;
    }
    const Entry* entry = find_credential(id);
    if (entry == nullptr) {
        return Status(ErrorCode::NotFound, "No credential has that id");
    }
    if (!entry->has_password) {
        return Status(ErrorCode::NoPassword, "That credential has no password");
    }
    SecretBytes body;
    const crypto::Status status = vault_file::get_secret(db_, key_, credential_slots_.at(id).record, body);
    if (status.code() == crypto::ErrorCode::Storage &&
        status.storage_code() == static_cast<int>(storage::ErrorCode::NotFound)) {
        return damaged("A password is missing from the vault file");
    }
    if (!status.ok()) {
        return from_crypto(status, "Could not read a password");
    }
    if (!record::decode_password(body, out)) {
        return damaged("A password in the vault file is damaged");
    }
    return Status();  // `body` (the padded plaintext) wipes itself here
}

// ---------------------------------------------------------------------------------------------
// Activity and previous passwords (D1)
// ---------------------------------------------------------------------------------------------

const std::vector<history::Event>& VaultSession::history_of(std::int64_t id) const {
    static const std::vector<history::Event> kNone;
    const auto found = history_.find(id);
    return found == history_.end() ? kNone : found->second.events;
}

std::vector<std::int64_t> VaultSession::old_password_dates(std::int64_t id) const {
    std::vector<std::int64_t> dates;
    const auto found = old_passwords_.find(id);
    if (found != old_passwords_.end()) {
        for (const OldPasswordSlot& old : found->second) {
            dates.push_back(old.retired_at);
        }
    }
    return dates;
}

Status VaultSession::old_password_of(std::int64_t id, std::size_t index, SecretBytes& out) {
    out.clear();
    if (Status status = require_unlocked(); !status.ok()) {
        return status;
    }
    const auto found = old_passwords_.find(id);
    if (found == old_passwords_.end() || index >= found->second.size()) {
        return Status(ErrorCode::NotFound, "No such previous password");
    }
    SecretBytes body;
    const crypto::Status status = vault_file::get_secret(db_, key_, found->second[index].record, body);
    if (!status.ok()) {
        return from_crypto(status, "Could not read a previous password");
    }
    if (!record::decode_password(body, out)) {
        return damaged("A previous password in the vault file is damaged");
    }
    return Status();
}

Status VaultSession::record_use(std::int64_t id, history::EventKind kind, std::int64_t now) {
    if (Status status = require_unlocked(); !status.ok()) {
        return status;
    }
    if (!history::is_use(kind)) {
        return invalid("Only a use can be recorded this way");
    }
    const auto found = credential_slots_.find(id);
    if (found == credential_slots_.end()) {
        return Status(ErrorCode::NotFound, "No credential has that id");
    }
    Entry stored = *find_credential(id);
    stored.last_used_at = now;
    HistorySlot log;
    const auto found_log = history_.find(id);
    if (found_log != history_.end()) {
        log = found_log->second;
    } else {
        log.record = fresh_record_id();
    }
    history::add(log.events, {history::Event{now, kind, 0}});

    storage::Transaction transaction;
    Status status = from_storage(storage::Transaction::begin(db_, transaction), "Could not start saving");
    if (status.ok()) {
        status = put_credential(found->second.record, stored, found->second.position);
    }
    if (status.ok()) {
        status = put_history(log.record, id, log.events);
    }
    if (status.ok()) {
        status = from_storage(transaction.commit(), "Could not save the changes");
    }
    wipe_entry(stored);
    if (!status.ok()) {
        return status;
    }
    find_by_id(data_.entries, id)->last_used_at = now;
    history_[id] = std::move(log);
    return Status();
}

Status VaultSession::clear_history(std::int64_t id) {
    if (Status status = require_unlocked(); !status.ok()) {
        return status;
    }
    if (credential_slots_.count(id) == 0) {
        return Status(ErrorCode::NotFound, "No credential has that id");
    }
    storage::Transaction transaction;
    Status status = from_storage(storage::Transaction::begin(db_, transaction), "Could not start saving");
    if (status.ok()) {
        status = delete_extras(id);
    }
    if (status.ok()) {
        status = from_storage(transaction.commit(), "Could not save the changes");
    }
    if (status.ok()) {
        forget_extras(id);
    }
    return status;
}

Status VaultSession::clear_password_history() {
    if (Status status = require_unlocked(); !status.ok()) {
        return status;
    }
    storage::Transaction transaction;
    Status status = from_storage(storage::Transaction::begin(db_, transaction), "Could not start saving");
    for (const auto& [id, kept] : old_passwords_) {
        for (const OldPasswordSlot& old : kept) {
            if (!status.ok()) {
                break;
            }
            const storage::Status deleted = db_.delete_record(old.record);  // its secret goes with it
            if (!deleted.ok() && deleted.code() != storage::ErrorCode::NotFound) {
                status = from_storage(deleted, "Could not delete a previous password");
            }
        }
    }
    if (status.ok()) {
        status = from_storage(transaction.commit(), "Could not save the changes");
    }
    if (status.ok()) {
        old_passwords_.clear();
    }
    return status;
}

Status VaultSession::delete_extras(std::int64_t id) {
    std::vector<storage::RecordId> records;
    if (const auto found = history_.find(id); found != history_.end()) {
        records.push_back(found->second.record);
    }
    if (const auto found = old_passwords_.find(id); found != old_passwords_.end()) {
        for (const OldPasswordSlot& old : found->second) {
            records.push_back(old.record);
        }
    }
    for (const storage::RecordId& record : records) {
        const storage::Status deleted = db_.delete_record(record);  // a previous password's secret goes with it
        if (!deleted.ok() && deleted.code() != storage::ErrorCode::NotFound) {
            return from_storage(deleted, "Could not delete a credential's activity");
        }
    }
    return Status();
}

void VaultSession::forget_extras(std::int64_t id) {
    history_.erase(id);
    old_passwords_.erase(id);
}

Status VaultSession::put_history(const storage::RecordId& record, std::int64_t id,
                                 const std::vector<history::Event>& events) {
    std::optional<storage::Bytes> body = record::encode_history(record::HistoryRecord{id, events});
    if (!body) {
        return invalid("A credential's activity could not be stored");
    }
    const crypto::Status status = vault_file::put_record(db_, key_, record, *body);
    wipe_bytes(*body);
    return from_crypto(status, "Could not save a credential's activity");
}

Status VaultSession::keep_old_password(std::int64_t id, const storage::RecordId& credential_record, std::int64_t now,
                                       std::vector<storage::RecordId>& picked, std::vector<OldPasswordSlot>& kept) {
    const auto found = old_passwords_.find(id);
    kept = found != old_passwords_.end() ? found->second : std::vector<OldPasswordSlot>{};
    SecretBytes body;
    if (!vault_file::get_secret(db_, key_, credential_record, body).ok()) {
        // The password being replaced can't be read (e.g. damaged): it can't be kept, but that
        // mustn't stop the new one, which is just what a damaged password needs.
        return Status();
    }
    const std::int64_t sequence = kept.empty() ? 0 : kept.front().sequence + 1;
    std::optional<storage::Bytes> details = record::encode_old_password(record::OldPasswordRecord{id, now, sequence});
    if (!details) {
        return invalid("A previous password could not be kept");
    }
    const storage::RecordId record = fresh_record_id(picked);
    picked.push_back(record);
    Status status = from_crypto(vault_file::put_record(db_, key_, record, *details), "Could not keep a previous password");
    if (status.ok()) {
        // The same encrypted-by-record body format as a credential's password, bound to this record.
        status = from_crypto(vault_file::put_secret(db_, key_, record, body), "Could not keep a previous password");
    }
    if (!status.ok()) {
        return status;
    }
    kept.insert(kept.begin(), OldPasswordSlot{record, now, sequence});
    while (kept.size() > history::kMaxOldPasswords) {  // the oldest go, and their secrets with them
        const storage::Status deleted = db_.delete_record(kept.back().record);
        if (!deleted.ok() && deleted.code() != storage::ErrorCode::NotFound) {
            return from_storage(deleted, "Could not delete an old previous password");
        }
        kept.pop_back();
    }
    return Status();
}

// ---------------------------------------------------------------------------------------------
// Categories
// ---------------------------------------------------------------------------------------------

Status VaultSession::save_category(const Category& category, std::size_t new_position) {
    if (Status status = require_unlocked(); !status.ok()) {
        return status;
    }
    if (category.id <= 0) {
        return invalid("A category id must be positive");
    }
    const auto found = category_slots_.find(category.id);
    const bool is_new = found == category_slots_.end();
    Category stored = category;  // a copy: `category` may be an element of data_ itself

    storage::Transaction transaction;
    if (storage::Status status = storage::Transaction::begin(db_, transaction); !status.ok()) {
        return from_storage(status, "Could not start saving");
    }
    Slot slot;
    std::size_t at = 0;
    Status status;
    if (!is_new) {
        slot = found->second;
        status = put_category(slot.record, stored, slot.position);
    } else {
        slot.record = fresh_record_id();
        at = std::min(new_position, data_.categories.size());
        status = write_positions(pointers(data_.categories, &stored, at), category_slots_, &stored, slot.record,
                                 [this](const storage::RecordId& record, const Category& item, std::int64_t position) {
                                     return put_category(record, item, position);
                                 });
    }
    if (status.ok()) {
        status = from_storage(transaction.commit(), "Could not save the changes");
    }
    if (!status.ok()) {
        wipe_category(stored);
        return status;
    }
    if (!is_new) {
        Category* current = find_by_id(data_.categories, category.id);
        wipe_category(*current);
        *current = std::move(stored);
    } else {
        category_slots_[stored.id] = slot;
        data_.categories.insert(data_.categories.begin() + static_cast<std::ptrdiff_t>(at), std::move(stored));
        renumber(data_.categories, category_slots_);
    }
    return Status();
}

Status VaultSession::delete_category(std::int64_t id, CategoryCredentials credentials) {
    if (Status status = require_unlocked(); !status.ok()) {
        return status;
    }
    const auto found = category_slots_.find(id);
    if (found == category_slots_.end()) {
        return Status(ErrorCode::NotFound, "No category has that id");
    }
    const bool clear_default = settings_.default_category == id;
    const storage::RecordId settings_record = settings_record_ ? *settings_record_ : fresh_record_id();
    Settings next_settings = settings_;
    next_settings.default_category.reset();

    storage::Transaction transaction;
    if (storage::Status status = storage::Transaction::begin(db_, transaction); !status.ok()) {
        return from_storage(status, "Could not start saving");
    }
    Status status = from_storage(db_.delete_record(found->second.record), "Could not delete a category");
    for (const Entry& entry : data_.entries) {
        if (!status.ok()) {
            break;
        }
        if (entry.category_id != id) {
            continue;
        }
        const Slot& slot = credential_slots_.at(entry.id);
        if (credentials == CategoryCredentials::Delete) {
            status = from_storage(db_.delete_record(slot.record), "Could not delete a credential");
            if (status.ok()) {
                status = delete_extras(entry.id);
            }
        } else {
            Entry uncategorized = entry;
            uncategorized.category_id.reset();
            status = put_credential(slot.record, uncategorized, slot.position);
            wipe_entry(uncategorized);
        }
    }
    if (status.ok() && clear_default) {
        status = put_settings(settings_record, next_settings);
    }
    if (status.ok()) {
        status = from_storage(transaction.commit(), "Could not save the changes");
    }
    if (!status.ok()) {
        wipe_secret(next_settings.generator_preset);
        return status;
    }

    // Saved: now what data() shows.
    category_slots_.erase(found);
    const auto it = std::find_if(data_.categories.begin(), data_.categories.end(),
                                 [id](const Category& category) { return category.id == id; });
    wipe_category(*it);
    data_.categories.erase(it);
    if (credentials == CategoryCredentials::Delete) {
        // remove_if keeps the others in order; the removed ones are wiped first.
        for (Entry& entry : data_.entries) {
            if (entry.category_id == id) {
                forget_extras(entry.id);
                credential_slots_.erase(entry.id);
                wipe_entry(entry);  // also resets category_id, so mark it for removal below
                entry.id = 0;       // ids are always > 0 in a session: 0 marks "deleted"
            }
        }
        data_.entries.erase(std::remove_if(data_.entries.begin(), data_.entries.end(),
                                           [](const Entry& entry) { return entry.id == 0; }),
                            data_.entries.end());
    } else {
        for (Entry& entry : data_.entries) {
            if (entry.category_id == id) {
                entry.category_id.reset();
            }
        }
    }
    if (clear_default) {
        settings_.default_category.reset();
        settings_record_ = settings_record;
    }
    wipe_secret(next_settings.generator_preset);
    return Status();
}

Status VaultSession::save_category_order(const std::vector<std::int64_t>& ids) {
    if (Status status = require_unlocked(); !status.ok()) {
        return status;
    }
    if (!is_rearrangement(ids, category_slots_)) {
        return invalid("The new order must list every category exactly once");
    }
    storage::Transaction transaction;
    if (storage::Status status = storage::Transaction::begin(db_, transaction); !status.ok()) {
        return from_storage(status, "Could not start saving");
    }
    const storage::RecordId none{};
    Status status = write_positions(pointers_in_order(data_.categories, ids), category_slots_,
                                    static_cast<const Category*>(nullptr), none,
                                    [this](const storage::RecordId& record, const Category& item, std::int64_t position) {
                                        return put_category(record, item, position);
                                    });
    if (status.ok()) {
        status = from_storage(transaction.commit(), "Could not save the new order");
    }
    if (!status.ok()) {
        return status;
    }
    rearrange(data_.categories, ids);
    renumber(data_.categories, category_slots_);
    return Status();
}

// ---------------------------------------------------------------------------------------------
// Settings and presets
// ---------------------------------------------------------------------------------------------

Status VaultSession::save_settings(const Settings& settings) {
    if (Status status = require_unlocked(); !status.ok()) {
        return status;
    }
    const Settings clean = sanitized(settings);
    const storage::RecordId record = settings_record_ ? *settings_record_ : fresh_record_id();
    storage::Transaction transaction;
    if (storage::Status status = storage::Transaction::begin(db_, transaction); !status.ok()) {
        return from_storage(status, "Could not start saving");
    }
    Status status = put_settings(record, clean);
    if (status.ok()) {
        status = from_storage(transaction.commit(), "Could not save the settings");
    }
    if (!status.ok()) {
        return status;
    }
    wipe_secret(settings_.generator_preset);
    settings_ = clean;
    settings_record_ = record;
    if (!clean.keep_password_history && !old_passwords_.empty()) {
        return clear_password_history();  // D1: off means none are kept, the earlier ones included
    }
    return Status();
}

Status VaultSession::save_presets(const std::vector<GeneratorPreset>& presets) {
    if (Status status = require_unlocked(); !status.ok()) {
        return status;
    }
    // Encode all first: one that can't be stored refuses the whole set, before any change.
    std::vector<storage::Bytes> bodies;
    bodies.reserve(presets.size());
    for (const GeneratorPreset& preset : presets) {
        std::optional<storage::Bytes> body = record::encode_generator_preset(preset);
        if (!body) {
            for (storage::Bytes& done : bodies) {
                wipe_bytes(done);
            }
            return invalid("A generator rule has a value that is too long or out of range");
        }
        bodies.push_back(std::move(*body));
    }
    // Fresh ids for the new set: all distinct from each other and from every record kept.
    std::vector<storage::RecordId> records;
    records.reserve(presets.size());
    while (records.size() < presets.size()) {
        const storage::RecordId id = fresh_record_id();
        if (std::find(records.begin(), records.end(), id) == records.end()) {
            records.push_back(id);
        }
    }

    Status status;
    {
        storage::Transaction transaction;
        if (storage::Status begun = storage::Transaction::begin(db_, transaction); !begun.ok()) {
            status = from_storage(begun, "Could not start saving");
        }
        for (const storage::RecordId& old : preset_records_) {
            if (!status.ok()) {
                break;
            }
            status = from_storage(db_.delete_record(old), "Could not delete a generator rule");
        }
        for (std::size_t i = 0; status.ok() && i < bodies.size(); ++i) {
            status = from_crypto(vault_file::put_record(db_, key_, records[i], bodies[i]),
                                 "Could not save a generator rule");
        }
        if (status.ok()) {
            status = from_storage(transaction.commit(), "Could not save the generator rules");
        }
    }
    for (storage::Bytes& body : bodies) {
        wipe_bytes(body);
    }
    if (!status.ok()) {
        return status;
    }
    wipe_all(presets_, wipe_preset);
    presets_ = presets;
    std::stable_sort(presets_.begin(), presets_.end(),
                     [](const GeneratorPreset& a, const GeneratorPreset& b) { return a.name < b.name; });
    preset_records_ = std::move(records);
    return Status();
}

// ---------------------------------------------------------------------------------------------
// Website icons (W2)
// ---------------------------------------------------------------------------------------------

Status VaultSession::save_site_icon(const site_icon::SiteIcon& icon) {
    if (Status status = require_unlocked(); !status.ok()) {
        return status;
    }
    std::optional<storage::Bytes> body = record::encode_site_icon(icon);
    if (!body) {
        return invalid("A website icon can't be stored");
    }
    const auto known = site_icon_records_.find(icon.host);
    const storage::RecordId record = known != site_icon_records_.end() ? known->second : fresh_record_id();
    Status status;
    {
        storage::Transaction transaction;
        if (storage::Status begun = storage::Transaction::begin(db_, transaction); !begun.ok()) {
            status = from_storage(begun, "Could not start saving");
        }
        if (status.ok()) {
            status = from_crypto(vault_file::put_record(db_, key_, record, *body), "Could not save a website icon");
        }
        if (status.ok()) {
            status = from_storage(transaction.commit(), "Could not save a website icon");
        }
    }
    wipe_bytes(*body);
    if (!status.ok()) {
        return status;
    }
    site_icons_[icon.host] = icon;
    site_icon_records_[icon.host] = record;
    return Status();
}

Status VaultSession::delete_site_icons() {
    if (Status status = require_unlocked(); !status.ok()) {
        return status;
    }
    Status status;
    {
        storage::Transaction transaction;
        if (storage::Status begun = storage::Transaction::begin(db_, transaction); !begun.ok()) {
            status = from_storage(begun, "Could not start saving");
        }
        for (const auto& [host, record] : site_icon_records_) {
            if (!status.ok()) {
                break;
            }
            status = from_storage(db_.delete_record(record), "Could not delete a website icon");
        }
        for (const auto& [host, record] : site_banner_records_) {
            if (!status.ok()) {
                break;
            }
            status = from_storage(db_.delete_record(record), "Could not delete a website banner");
        }
        if (status.ok()) {
            status = from_storage(transaction.commit(), "Could not delete the website icons");
        }
    }
    if (!status.ok()) {
        return status;
    }
    for (auto& [host, icon] : site_icons_) {
        wipe_secret(icon.host);
        wipe_bytes(icon.png);
    }
    site_icons_.clear();
    site_icon_records_.clear();
    for (auto& [host, banner] : site_banners_) {
        wipe_secret(banner.host);
        wipe_bytes(banner.jpeg);
    }
    site_banners_.clear();
    site_banner_records_.clear();
    return Status();
}

Status VaultSession::save_site_banner(const site_icon::SiteBanner& banner) {
    if (Status status = require_unlocked(); !status.ok()) {
        return status;
    }
    std::optional<storage::Bytes> body = record::encode_site_banner(banner);
    if (!body) {
        return invalid("A website banner can't be stored");
    }
    const auto known = site_banner_records_.find(banner.host);
    const storage::RecordId record = known != site_banner_records_.end() ? known->second : fresh_record_id();
    Status status;
    {
        storage::Transaction transaction;
        if (storage::Status begun = storage::Transaction::begin(db_, transaction); !begun.ok()) {
            status = from_storage(begun, "Could not start saving");
        }
        if (status.ok()) {
            status = from_crypto(vault_file::put_record(db_, key_, record, *body), "Could not save a website banner");
        }
        if (status.ok()) {
            status = from_storage(transaction.commit(), "Could not save a website banner");
        }
    }
    wipe_bytes(*body);
    if (!status.ok()) {
        return status;
    }
    site_banners_[banner.host] = banner;
    site_banner_records_[banner.host] = record;
    return Status();
}

// ---------------------------------------------------------------------------------------------
// Master password
// ---------------------------------------------------------------------------------------------

Status VaultSession::check_master_password(std::string_view master_password) {
    // Prove it the same way unlock does: derive its key and unwrap the stored vault key.
    crypto::KdfParams params;
    crypto::Bytes wrapped;
    if (crypto::Status status = vault_file::read_key_header(db_, params, wrapped); !status.ok()) {
        return from_crypto(status, "Could not read the vault's key settings");
    }
    crypto::SecureKey check;
    if (crypto::Status status = crypto::unlock_vault_key(master_password, params, wrapped, check); !status.ok()) {
        return from_crypto(status, "The current master password was not accepted");
    }
    if (!check.equals(key_)) {  // can't happen unless the file changed under the session
        return damaged("The vault file's key doesn't match the open vault");
    }
    return Status();
}  // `check` is wiped here

Status VaultSession::change_master_password(std::string_view current, std::string_view next,
                                            const crypto::KdfCost& cost) {
    if (Status status = require_unlocked(); !status.ok()) {
        return status;
    }
    if (Status status = check_master_password(current); !status.ok()) {
        return status;
    }
    crypto::KdfParams new_params;
    crypto::Bytes new_wrapped;
    if (crypto::Status status = crypto::rewrap_vault_key(key_, next, cost, new_params, new_wrapped); !status.ok()) {
        return from_crypto(status, "Could not protect the vault key with the new master password",
                           ErrorCode::Invalid);
    }
    storage::Transaction transaction;
    if (storage::Status status = storage::Transaction::begin(db_, transaction); !status.ok()) {
        return from_storage(status, "Could not start saving");
    }
    if (crypto::Status status = vault_file::write_key_header(db_, new_params, new_wrapped); !status.ok()) {
        return from_crypto(status, "Could not save the new master password");
    }
    return from_storage(transaction.commit(), "Could not save the new master password");
}

// ---------------------------------------------------------------------------------------------
// Recovery key (R6)
// ---------------------------------------------------------------------------------------------

Status VaultSession::make_recovery_key(std::string_view master_password, const crypto::KdfCost& cost,
                                       SecretBytes& code_out) {
    code_out.clear();
    if (Status status = require_unlocked(); !status.ok()) {
        return status;
    }
    pending_recovery_.reset();
    if (Status status = check_master_password(master_password); !status.ok()) {
        return status;
    }
    SecretBytes code;
    if (!recovery::generate_code(code)) {
        return Status(ErrorCode::Failed, "Could not make a recovery key");
    }
    const std::string_view code_text(reinterpret_cast<const char*>(code.data()), code.size());
    crypto::KdfParams params;
    crypto::Bytes wrapped;
    if (crypto::Status status =
            crypto::rewrap_vault_key(key_, code_text, cost, params, wrapped, crypto::KeyUse::Recovery);
        !status.ok()) {
        return from_crypto(status, "Could not protect the vault key with the recovery key", ErrorCode::Invalid);
    }
    pending_recovery_ = PendingRecovery{params, std::move(wrapped)};
    code_out = std::move(code);
    return Status();
}

Status VaultSession::save_recovery_key() {
    if (Status status = require_unlocked(); !status.ok()) {
        return status;
    }
    if (!pending_recovery_) {
        return Status(ErrorCode::NotFound, "No recovery key is waiting to be saved");
    }
    storage::Transaction transaction;
    if (storage::Status status = storage::Transaction::begin(db_, transaction); !status.ok()) {
        return from_storage(status, "Could not start saving");
    }
    if (crypto::Status status = vault_file::write_recovery(db_, pending_recovery_->params, pending_recovery_->wrapped);
        !status.ok()) {
        return from_crypto(status, "Could not save the recovery key");
    }
    if (Status status = from_storage(transaction.commit(), "Could not save the recovery key"); !status.ok()) {
        return status;  // still pending: the caller may try again
    }
    pending_recovery_.reset();
    has_recovery_ = true;
    return Status();
}

void VaultSession::discard_recovery_key() { pending_recovery_.reset(); }

Status VaultSession::remove_recovery_key(std::string_view master_password) {
    if (Status status = require_unlocked(); !status.ok()) {
        return status;
    }
    if (Status status = check_master_password(master_password); !status.ok()) {
        return status;
    }
    storage::Transaction transaction;
    if (storage::Status status = storage::Transaction::begin(db_, transaction); !status.ok()) {
        return from_storage(status, "Could not start saving");
    }
    if (storage::Status status = db_.delete_recovery(); !status.ok()) {
        return from_storage(status, "Could not remove the recovery key");
    }
    if (Status status = from_storage(transaction.commit(), "Could not remove the recovery key"); !status.ok()) {
        return status;
    }
    has_recovery_ = false;
    return Status();
}

// ---------------------------------------------------------------------------------------------
// Backup and restore (B1)
// ---------------------------------------------------------------------------------------------

namespace {

std::filesystem::path with_suffix(const std::filesystem::path& path, const char* suffix) {
    std::filesystem::path result = path;
    result += suffix;
    return result;
}

// Removes a file and its (empty) rollback journal; fine if neither is there.
void remove_quietly(const std::filesystem::path& path) {
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
    std::filesystem::remove(with_suffix(path, "-journal"), ignored);
}

bool same_file(const std::filesystem::path& a, const std::filesystem::path& b) {
    std::error_code error;
    const bool same = std::filesystem::equivalent(a, b, error);
    return !error && same;
}

}  // namespace

std::filesystem::path VaultSession::before_restore_path(const std::filesystem::path& vault) {
    std::filesystem::path name = vault.stem();
    name += "-before-restore";
    name += vault.extension();
    return vault.parent_path() / name;
}

Status VaultSession::make_backup(const std::filesystem::path& target, std::int64_t now) {
    if (Status status = require_unlocked(); !status.ok()) {
        return status;
    }
    if (target.empty() || same_file(target, path_)) {
        return invalid("A backup can't replace the vault itself");
    }
    // The time goes into the vault first, so the copy carries it too (a restored vault then
    // shows when that backup was made). Put back if the copy fails.
    // The backup is also added to the list the Backups dialog shows (newest first, one per path).
    const Settings previous = settings_;
    Settings stamped = settings_;
    stamped.last_backup_at = now;
    std::error_code absolute_error;
    const std::filesystem::path where = std::filesystem::absolute(target, absolute_error);
    stamped.backups.insert(stamped.backups.begin(),
                           BackupRecord{now, (absolute_error ? target : where).u8string()});
    if (Status status = save_settings(stamped); !status.ok()) {
        return status;
    }
    const std::filesystem::path part = with_suffix(target, ".part");
    remove_quietly(part);  // left over from a backup that was interrupted
    Status status = from_storage(db_.backup_to(part), "Could not write the backup");
    if (status.ok()) {
        std::error_code error;
        std::filesystem::remove(target, error);  // the person chose to replace it
        std::filesystem::rename(part, target, error);
        if (error) {
            status = Status(ErrorCode::StorageFailed, "Could not finish writing the backup");
        }
    }
    remove_quietly(part);
    if (!status.ok()) {
        Settings back = settings_;
        back.last_backup_at = previous.last_backup_at;
        back.backups = previous.backups;
        static_cast<void>(save_settings(back));
    }
    return status;
}

Status VaultSession::forget_backup(std::string_view path) {
    if (Status status = require_unlocked(); !status.ok()) {
        return status;
    }
    Settings changed = settings_;
    changed.backups.erase(std::remove_if(changed.backups.begin(), changed.backups.end(),
                                         [path](const BackupRecord& b) { return b.path == path; }),
                          changed.backups.end());
    if (changed.backups.size() == settings_.backups.size()) {
        return Status();  // not in the list: nothing to do
    }
    return save_settings(changed);
}

bool VaultSession::discard_before_restore(const std::filesystem::path& vault) {
    const std::filesystem::path before = before_restore_path(vault);
    remove_quietly(before);
    return !exists(before);
}

Status VaultSession::restore_backup(const std::filesystem::path& backup, const std::filesystem::path& vault,
                                    std::string_view current_master_password, const RestoreSecret& secret,
                                    RestoreResult& result) {
    result = RestoreResult{};
    if (vault.empty()) {
        return invalid("No vault path");
    }
    if (is_unlocked()) {
        if (!same_file(vault, path_)) {
            return invalid("Restore replaces this session's own vault");
        }
        if (Status status = check_master_password(current_master_password); !status.ok()) {
            result.current_password_wrong = status.code() == ErrorCode::WrongPasswordOrDamaged;
            return status;  // the current vault stays exactly as it is
        }
    } else if (db_.is_open() || !key_.empty()) {
        return Status(ErrorCode::Failed, "The session is half open");
    }
    std::error_code error;
    if (!std::filesystem::is_regular_file(std::filesystem::symlink_status(backup, error))) {
        return Status(ErrorCode::FileMissing, "The backup file doesn't exist");
    }
    if (exists(vault) && same_file(backup, vault)) {
        return invalid("That file is the vault itself");
    }
    const bool use_recovery = !secret.recovery_code.empty();
    if (use_recovery && secret.new_master_password.empty()) {
        return invalid("The new master password is empty");
    }
    if (!use_recovery && secret.backup_password.empty()) {
        return invalid("The backup's master password is empty");
    }

    // 1. A working copy next to the vault; the backup file itself is never opened for writing.
    const std::filesystem::path copy = with_suffix(vault, ".restore");
    remove_quietly(copy);
    std::filesystem::copy_file(backup, copy, error);
    if (error) {
        remove_quietly(copy);
        return Status(ErrorCode::StorageFailed, "Could not copy the backup");
    }

    // 2. It must open with what the person typed (this also upgrades an older layout, on the copy).
    std::size_t items = 0;
    {
        VaultSession check;
        Status opened = use_recovery
                            ? check.recover(copy, secret.recovery_code, secret.new_master_password, secret.cost)
                            : check.unlock(copy, secret.backup_password);
        if (!opened.ok()) {
            check.lock();
            remove_quietly(copy);
            if (opened.code() == ErrorCode::FileMissing) {
                return Status(ErrorCode::Damaged, "The backup isn't a VAULT file");
            }
            return opened;
        }
        items = check.data().entries.size();
        check.lock();
    }

    // 3. The swap: the current vault (if any) aside, the copy in its place. The list of backups
    //    made is the person's, not the backup's: it is carried over (step 5), so restoring an old
    //    backup doesn't make the newer backups disappear from the Backups dialog.
    const bool carry = is_unlocked();
    const std::vector<BackupRecord> made = settings_.backups;
    const std::int64_t last_made = settings_.last_backup_at;
    lock();
    const std::filesystem::path before = before_restore_path(vault);
    const bool had_vault = exists(vault);
    if (had_vault) {
        remove_quietly(before);
        std::filesystem::rename(vault, before, error);
        if (error) {
            remove_quietly(copy);
            return Status(ErrorCode::StorageFailed, "Could not set the current vault aside");
        }
        std::error_code ignored;
        std::filesystem::remove(with_suffix(vault, "-journal"), ignored);
    }
    auto put_back = [&] {
        remove_quietly(vault);
        if (had_vault) {
            std::error_code ignored;
            std::filesystem::rename(before, vault, ignored);
        }
    };
    std::filesystem::rename(copy, vault, error);
    if (error) {
        remove_quietly(copy);
        put_back();
        return Status(ErrorCode::StorageFailed, "Could not put the backup in place");
    }

    // 4. Open the restored vault.
    const std::string_view password = use_recovery ? secret.new_master_password : secret.backup_password;
    if (Status opened = unlock(vault, password); !opened.ok()) {
        lock();
        put_back();
        return opened;
    }
    // 5. The backups list and last-backup time of the vault that was open, merged in.
    if (carry) {
        Settings merged = settings_;
        merged.backups.insert(merged.backups.end(), made.begin(), made.end());
        merged.last_backup_at = std::max(merged.last_backup_at, last_made);
        static_cast<void>(save_settings(merged));  // only the list: the restore itself worked
    }
    result.items = items;
    return Status();
}
// ---------------------------------------------------------------------------------------------
// Import and export (B2)
// ---------------------------------------------------------------------------------------------

Status VaultSession::import_items(const std::vector<transfer::ImportedItem>& items, std::int64_t now,
                                  ImportResult& result) {
    result = ImportResult{};
    if (Status status = require_unlocked(); !status.ok()) {
        return status;
    }
    if (items.empty()) {
        return Status();
    }
    // Folders -> categories: an existing one by name (case ignored), or a new one.
    std::map<std::string, std::int64_t> by_name;
    for (const Category& category : data_.categories) {
        by_name.emplace(ascii_lower(category.name), category.id);
    }
    std::vector<Category> new_categories;
    std::int64_t next_category = next_category_id();
    for (const transfer::ImportedItem& item : items) {
        if (item.folder.empty() || by_name.count(ascii_lower(item.folder)) != 0) {
            continue;
        }
        Category category;
        category.id = next_category++;
        category.name = item.folder;
        category.icon = "folder";
        by_name.emplace(ascii_lower(item.folder), category.id);
        new_categories.push_back(category);
    }

    // The new credentials, and their passwords' bodies (made first: if one can't be stored,
    // nothing at all is changed).
    std::vector<Entry> new_entries;
    std::vector<std::optional<SecretBytes>> bodies;
    new_entries.reserve(items.size());
    bodies.reserve(items.size());
    std::int64_t next_credential = next_credential_id();
    for (const transfer::ImportedItem& item : items) {
        Entry entry = item.details;
        entry.id = next_credential++;
        entry.category_id = item.folder.empty() ? std::nullopt
                                                : std::optional<std::int64_t>(by_name.at(ascii_lower(item.folder)));
        entry.has_password = !item.password.empty();
        if (entry.created_at <= 0) {
            entry.created_at = now;
        }
        if (entry.updated_at <= 0) {
            entry.updated_at = now;
        }
        if (entry.has_password) {
            std::optional<SecretBytes> body = record::encode_password(item.password);
            if (!body) {
                for (Entry& e : new_entries) {
                    wipe_entry(e);
                }
                wipe_entry(entry);
                return invalid("A password is too long or isn't valid text");
            }
            bodies.push_back(std::move(body));
        } else {
            bodies.emplace_back();
        }
        new_entries.push_back(std::move(entry));
    }

    storage::Transaction transaction;
    if (storage::Status status = storage::Transaction::begin(db_, transaction); !status.ok()) {
        for (Entry& e : new_entries) {
            wipe_entry(e);
        }
        return from_storage(status, "Could not start saving");
    }
    std::vector<Slot> category_slots;
    std::vector<Slot> entry_slots;
    Status status;
    for (std::size_t i = 0; status.ok() && i < new_categories.size(); ++i) {
        Slot slot{fresh_record_id(), static_cast<std::int64_t>(data_.categories.size() + i)};
        status = put_category(slot.record, new_categories[i], slot.position);
        category_slots.push_back(slot);
    }
    for (std::size_t i = 0; status.ok() && i < new_entries.size(); ++i) {
        Slot slot{fresh_record_id(), static_cast<std::int64_t>(data_.entries.size() + i)};
        status = put_credential(slot.record, new_entries[i], slot.position);
        if (status.ok() && bodies[i]) {
            status = from_crypto(vault_file::put_secret(db_, key_, slot.record, *bodies[i]), "Could not save a password");
        }
        entry_slots.push_back(slot);
    }
    if (status.ok()) {
        status = from_storage(transaction.commit(), "Could not save the imported items");
    }
    if (!status.ok()) {
        for (Entry& e : new_entries) {
            wipe_entry(e);
        }
        return status;  // rolled back: nothing was added
    }
    for (std::size_t i = 0; i < new_categories.size(); ++i) {
        category_slots_[new_categories[i].id] = category_slots[i];
        result.category_ids.push_back(new_categories[i].id);
        data_.categories.push_back(std::move(new_categories[i]));
    }
    for (std::size_t i = 0; i < new_entries.size(); ++i) {
        credential_slots_[new_entries[i].id] = entry_slots[i];
        result.credential_ids.push_back(new_entries[i].id);
        data_.entries.push_back(std::move(new_entries[i]));
    }
    return Status();
}

Status VaultSession::undo_import(const ImportResult& imported) {
    if (Status status = require_unlocked(); !status.ok()) {
        return status;
    }
    std::vector<std::int64_t> still_there;
    for (const std::int64_t id : imported.credential_ids) {
        if (credential_slots_.count(id) != 0) {
            still_there.push_back(id);
        }
    }
    if (Status status = delete_credentials(still_there); !status.ok()) {
        return status;
    }
    for (const std::int64_t id : imported.category_ids) {
        const bool empty = std::none_of(data_.entries.begin(), data_.entries.end(), [id](const Entry& e) {
            return e.category_id && *e.category_id == id;
        });
        if (empty && category_slots_.count(id) != 0) {
            if (Status status = delete_category(id, CategoryCredentials::KeepUncategorized); !status.ok()) {
                return status;
            }
        }
    }
    return Status();
}

Status VaultSession::export_csv(const std::filesystem::path& target, std::string_view master_password,
                                std::size_t& exported) {
    exported = 0;
    if (Status status = require_unlocked(); !status.ok()) {
        return status;
    }
    if (target.empty() || same_file(target, path_)) {
        return invalid("An export can't replace the vault itself");
    }
    if (Status status = check_master_password(master_password); !status.ok()) {
        return status;
    }
    const std::filesystem::path part = with_suffix(target, ".part");
    remove_quietly(part);
    Status status;
    {
        std::ofstream out;
        out.rdbuf()->pubsetbuf(nullptr, 0);  // unbuffered: no copy of a line waits in a buffer
        out.open(part, std::ios::binary | std::ios::trunc);
        if (!out) {
            return Status(ErrorCode::StorageFailed, "Could not create the export file");
        }
        const std::string header = transfer::export_header();
        out.write(header.data(), static_cast<std::streamsize>(header.size()));
        for (const Entry& entry : data_.entries) {
            SecretBytes password;
            if (entry.has_password) {
                if (Status read = password_of(entry.id, password); !read.ok()) {
                    status = read;
                    break;
                }
            }
            std::string folder;
            if (entry.category_id) {
                if (const Category* category = find_category(*entry.category_id)) {
                    folder = category->name;
                }
            }
            std::string line = transfer::export_row(
                entry, std::string_view(reinterpret_cast<const char*>(password.data()), password.size()), folder);
            out.write(line.data(), static_cast<std::streamsize>(line.size()));
            wipe_secret(line);
            if (!out) {
                status = Status(ErrorCode::StorageFailed, "Could not write the export file");
                break;
            }
            ++exported;
        }
        out.close();
        if (status.ok() && !out) {
            status = Status(ErrorCode::StorageFailed, "Could not finish the export file");
        }
    }
    if (status.ok()) {
        std::error_code error;
        std::filesystem::remove(target, error);  // the person chose to replace it
        std::filesystem::rename(part, target, error);
        if (error) {
            status = Status(ErrorCode::StorageFailed, "Could not finish the export file");
        }
    }
    if (!status.ok()) {
        exported = 0;
        std::error_code ignored;
        std::filesystem::remove(part, ignored);  // never leave half the passwords lying around
    }
    return status;
}
}  // namespace vault::core
