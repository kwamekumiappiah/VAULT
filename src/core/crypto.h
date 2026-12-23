#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/secret_bytes.h"

// Cryptography for the vault file (M15). Everything here is libsodium; nothing is home-made.
// This module knows nothing about SQLite: it turns bytes into bytes. vault_file.h connects it to
// the database (storage.h).
//
// Words used below:
//   KDF    key-derivation function. Turns a password into a key. VAULT uses Argon2id, which is
//          deliberately slow and memory-hungry, so an attacker who steals the file can only try a
//          few guesses per second per computer instead of billions.
//   salt   16 random bytes stored next to the KDF settings. Two vaults with the same password get
//          different keys, so an attacker can't precompute one table of guesses for everyone.
//   KEK    key-encryption key: the 32-byte key Argon2id derives from the master password. It is
//          used for one thing only: to wrap (encrypt) the vault key. It is wiped right after.
//   vault key   32 random bytes (made once, when the vault is created) that encrypt the data.
//          Because the data is encrypted with the vault key and not with the KEK, changing the
//          master password only re-wraps 32 bytes; nothing else has to be re-encrypted.
//   AEAD   authenticated encryption with associated data. VAULT uses XChaCha20-Poly1305:
//          XChaCha20 encrypts; Poly1305 adds a 16-byte tag, a checksum only the key holder can
//          make. Decrypting checks the tag first, so any change to the ciphertext (or using the
//          wrong key) is detected and nothing is returned.
//   associated data (AD)   bytes that are covered by the tag but not stored in the ciphertext.
//          VAULT puts "where this blob belongs" there (record id, slot, versions, KDF settings).
//          The blob then only decrypts in its own place: copied elsewhere, the tag doesn't match.
//   nonce  "number used once": 24 random bytes per encryption. Encrypting twice with the same key
//          and nonce would leak the XOR of the two plaintexts, so every encryption draws a fresh
//          one. XChaCha20's nonce is long (192 bits) exactly so random nonces never collide.
//
// Layouts (all integers little-endian):
//
//   wrapped key (header.wrapped_key), exactly 73 bytes:
//     offset 0   1 byte    key-wrap version (kWrapVersion = 1)
//     offset 1   24 bytes  nonce
//     offset 25  32 bytes  the vault key, encrypted
//     offset 57  16 bytes  Poly1305 tag
//   its associated data, 49 bytes (never stored; rebuilt from the header when unwrapping):
//     "VAULTKEY" (8 ASCII bytes) | wrap version (1) | algorithm (8) | ops limit (8) |
//     mem limit (8) | salt (16)
//
//   encrypted blob (records.body and secrets.body), 41 bytes + the padded body:
//     offset 0   1 byte    blob version (kBlobVersion = 1)
//     offset 1   24 bytes  nonce
//     offset 25  n bytes   the padded body, encrypted
//     then       16 bytes  Poly1305 tag
//   its associated data, 26 bytes (never stored):
//     "VAULTREC" (8 ASCII bytes) | blob version (1) | slot (1) | record id (16)
//
// The AD prefixes keep the uses apart (domain separation), so a byte string made for one purpose
// can never be accepted for another:
//   "VAULTKEY"  the vault key wrapped under the master password
//   "VAULTRCV"  the vault key wrapped under the recovery code (R6); otherwise the same layout
//   "VAULTREC"  a record or secret blob
namespace vault::core::crypto {

using Bytes = std::vector<unsigned char>;

inline constexpr std::size_t kKeySize = 32;     // crypto_aead_xchacha20poly1305_ietf_KEYBYTES
inline constexpr std::size_t kSaltSize = 16;    // crypto_pwhash_SALTBYTES
inline constexpr std::size_t kNonceSize = 24;   // crypto_aead_xchacha20poly1305_ietf_NPUBBYTES
inline constexpr std::size_t kTagSize = 16;     // crypto_aead_xchacha20poly1305_ietf_ABYTES
inline constexpr std::size_t kRecordIdSize = 16;
using Salt = std::array<unsigned char, kSaltSize>;
using RecordId = std::array<unsigned char, kRecordIdSize>;  // the same type as storage::RecordId

inline constexpr std::uint8_t kWrapVersion = 1;
inline constexpr std::uint8_t kBlobVersion = 1;
inline constexpr std::size_t kWrappedKeySize = 1 + kNonceSize + kKeySize + kTagSize;  // 73
inline constexpr std::size_t kBlobOverhead = 1 + kNonceSize + kTagSize;               // 41

// The largest plaintext encrypt_blob accepts (and so the largest blob decrypt_blob reads): the
// biggest padded record body (record::kMaxBodySize, checked in vault_file.cpp).
inline constexpr std::size_t kMaxPlaintextSize = 64 * 1024;
inline constexpr std::size_t kMaxBlobSize = kMaxPlaintextSize + kBlobOverhead;

// The longest master password accepted, in bytes. Argon2id itself takes any length; this only
// refuses absurd input.
inline constexpr std::size_t kMaxPasswordBytes = 4096;

// --- Argon2id settings ---

// The algorithm id stored in the header: libsodium's crypto_pwhash_ALG_ARGON2ID13 (Argon2id,
// version 1.3). The only one VAULT accepts.
inline constexpr std::int64_t kAlgorithmArgon2id13 = 2;

// Bounds for settings read from a file (validate_kdf_params). The lower bounds are libsodium's
// minimums for Argon2id. The upper bounds stop a damaged or hostile file from making VAULT spend
// minutes or gigabytes on one unlock attempt (a denial of service): 10 passes over 1 GiB is about
// 5 s on the development machine, well above any setting VAULT writes. Memory must be a whole
// number of KiB, because Argon2 counts memory in KiB: 8192 and 8193 bytes would otherwise be two
// different header values that give the same key.
inline constexpr std::int64_t kMinOpsLimit = 1;                      // crypto_pwhash_OPSLIMIT_MIN
inline constexpr std::int64_t kMaxOpsLimit = 10;
inline constexpr std::int64_t kMinMemLimit = 8192;                   // crypto_pwhash_MEMLIMIT_MIN
inline constexpr std::int64_t kMaxMemLimit = 1024LL * 1024 * 1024;  // 1 GiB (= SENSITIVE)

// How much work one key derivation costs.
struct KdfCost {
    std::int64_t ops_limit = 0;  // passes over the memory (time cost)
    std::int64_t mem_limit = 0;  // bytes of memory
};

// The cost new vaults get: libsodium's MODERATE preset (3 passes over 256 MiB). Measured on the
// development machine (libsodium 1.0.22): about 0.33 s per unlock. INTERACTIVE (64 MiB) is about
// 0.05 s, which makes guessing 6 times cheaper for a thief; SENSITIVE (1 GiB) is about 2 s and
// can fail on a busy laptop with little free RAM. VAULT is unlocked a few times a day, so a third
// of a second is the best trade.
[[nodiscard]] KdfCost default_kdf_cost();
// The cheapest legal cost (libsodium's minimums). For tests only: never for a real vault.
[[nodiscard]] KdfCost minimum_kdf_cost();

// Everything needed to derive the KEK again: what goes into the header.
struct KdfParams {
    std::int64_t algorithm = kAlgorithmArgon2id13;
    std::int64_t ops_limit = 0;
    std::int64_t mem_limit = 0;
    Salt salt{};
};

// Which secret a wrapped vault key is locked with (R6). Part of the wrapped key's associated data,
// so a master-password wrap can't be passed off as a recovery wrap, or the other way round.
enum class KeyUse : std::uint8_t {
    Master,    // the master password (header.wrapped_key)
    Recovery,  // the recovery code (the recovery table, recovery_code.h)
};

// Where an encrypted blob lives. Part of its associated data, so a password blob can't be read
// as a details blob or the other way round.
enum class Slot : std::uint8_t {
    Record = 1,  // records.body: a credential's details, a category, the settings, a preset
    Secret = 2,  // secrets.body: a credential's password
};

enum class ErrorCode {
    None,
    BadParameters,           // KDF settings out of bounds or of an unknown algorithm
    WrongPasswordOrDamaged,  // unwrapping failed: wrong password, or damaged/tampered key data.
                             // Deliberately one code: VAULT can't tell the two apart, and
                             // shouldn't tell an attacker which one it was even if it could.
    Damaged,                 // an encrypted blob failed to decrypt (changed, moved, wrong key)
    UnsupportedVersion,      // a blob from a newer VAULT
    Invalid,                 // a bad argument (empty password, missing key, too large, ...)
    OutOfMemory,             // sodium_malloc or Argon2id couldn't get the memory
    Storage,                 // vault_file.h only: the database failed (see storage_code)
    Failed,                  // anything else (libsodium not initialized, ...)
};

// The outcome of an operation, in the style of storage::Status. The message is a fixed text:
// never a password, a key or any data.
class [[nodiscard]] Status {
public:
    Status() = default;  // ok
    Status(ErrorCode code, std::string message) : code_(code), message_(std::move(message)) {}
    // For ErrorCode::Storage: also keeps the storage::ErrorCode (as its number, so this header
    // doesn't need storage.h).
    Status(ErrorCode code, std::string message, int storage_code)
        : code_(code), message_(std::move(message)), storage_code_(storage_code) {}

    [[nodiscard]] bool ok() const { return code_ == ErrorCode::None; }
    [[nodiscard]] ErrorCode code() const { return code_; }
    [[nodiscard]] const std::string& message() const { return message_; }
    [[nodiscard]] int storage_code() const { return storage_code_; }

private:
    ErrorCode code_ = ErrorCode::None;
    std::string message_;
    int storage_code_ = 0;
};

// A 32-byte key in protected memory (RAII).
//
// The bytes live in memory from sodium_malloc, which libsodium surrounds with guard pages (a
// stray read or write just past the key crashes instead of leaking it) and locks into RAM (it is
// never written to the page file). While nobody is using the key, the memory is set to "no
// access" (sodium_mprotect_noaccess): even a bug elsewhere in VAULT that reads that address
// crashes rather than seeing the key. Code that needs the bytes opens an Access for as short a
// scope as possible; the memory is read-only while one is open and no-access again when the last
// one closes.
//
// wipe() (and the destructor) frees the memory with sodium_free, which overwrites it with zeros
// first. Not copyable (a copy would be one more place to wipe); movable.
//
// Use from one thread at a time. Moving or wiping a key while an Access to it is open is a bug;
// it doesn't crash (the Access then sees an empty key), and a moved key is always locked again.
class SecureKey {
public:
    SecureKey() = default;  // empty: holds no key
    ~SecureKey();
    SecureKey(const SecureKey&) = delete;
    SecureKey& operator=(const SecureKey&) = delete;
    SecureKey(SecureKey&& other) noexcept;
    SecureKey& operator=(SecureKey&& other) noexcept;

    // A fresh random key (randombytes_buf). `out`'s old key, if any, is wiped.
    [[nodiscard]] static Status generate(SecureKey& out);

    [[nodiscard]] bool empty() const { return data_ == nullptr; }
    // Wipes and frees the key now. Safe to call on an empty key.
    void wipe();
    // True while an Access is open (the memory is readable).
    [[nodiscard]] bool in_use() const { return readers_ > 0; }
    // Same key bytes? Constant time (sodium_memcmp), so the time taken says nothing about where
    // two keys differ. Two empty keys are not equal. For tests and checks.
    [[nodiscard]] bool equals(const SecureKey& other) const;

    // Scoped read access. While it lives, data() points at the key bytes (nullptr for an empty
    // key). Keep it on the stack and as short-lived as you can; never copy the bytes elsewhere.
    class Access {
    public:
        explicit Access(const SecureKey& key);
        ~Access();
        Access(const Access&) = delete;
        Access& operator=(const Access&) = delete;
        Access(Access&&) = delete;
        Access& operator=(Access&&) = delete;

        [[nodiscard]] const unsigned char* data() const { return key_.data_; }
        [[nodiscard]] static constexpr std::size_t size() { return kKeySize; }

    private:
        const SecureKey& key_;
        bool opened_ = false;
    };

private:
    friend class KeyWriter;  // crypto.cpp: fills a fresh key (random, or derived by Argon2id)

    unsigned char* data_ = nullptr;
    mutable int readers_ = 0;  // open Access objects; mutable because reading a key is const
};

// --- Key derivation ---

// Checks settings (from a file or a caller) against the bounds above. BadParameters if not ok.
[[nodiscard]] Status validate_kdf_params(const KdfParams& params);

// New settings for a new vault (or a new master password): Argon2id, `cost`, a fresh random salt.
[[nodiscard]] Status new_kdf_params(const KdfCost& cost, KdfParams& out);

// Argon2id(password, salt, ops, mem) -> the 32-byte KEK, into protected memory.
//
// The password is read in place and never copied, so there is nothing here to wipe; the caller
// wipes its own buffer as soon as this returns. It is taken as raw bytes (VAULT passes UTF-8).
// An empty password is refused (Invalid): the setup screen requires 12+ characters
// (master_password.h), so an empty one can only be a bug, and a vault "locked" with nothing
// would not be locked. Over kMaxPasswordBytes is refused too.
[[nodiscard]] Status derive_kek(std::string_view password, const KdfParams& params, SecureKey& out);

// --- Wrapping the vault key (low level: with a KEK you already have) ---

// Encrypts `vault_key` with `kek`, bound to `params` and `use` (associated data). `out` = 73 bytes.
[[nodiscard]] Status wrap_vault_key(const SecureKey& kek, const KdfParams& params, const SecureKey& vault_key,
                                    Bytes& out, KeyUse use = KeyUse::Master);
// The reverse. WrongPasswordOrDamaged for a wrong KEK, any changed byte of `wrapped` or
// `params`, a different `use`, or a `wrapped` of the wrong size or version.
[[nodiscard]] Status unwrap_vault_key(const SecureKey& kek, const KdfParams& params, const Bytes& wrapped,
                                      SecureKey& out, KeyUse use = KeyUse::Master);

// --- Whole steps (high level: from the master password; the KEK lives only inside) ---

// A new vault: new settings with `cost` and a fresh salt, a fresh random vault key, wrapped with
// the KEK from `password`. The KEK is wiped before this returns.
[[nodiscard]] Status create_vault_key(std::string_view password, const KdfCost& cost, KdfParams& params_out,
                                      Bytes& wrapped_out, SecureKey& vault_key_out);
// Unlock: derive the KEK from `password` and `params`, unwrap. The KEK is wiped before this
// returns. BadParameters if `params` are out of bounds (checked before any work, so a hostile
// file can't make Argon2id run for minutes); WrongPasswordOrDamaged if unwrapping fails.
// With KeyUse::Recovery, `password` is the recovery code (recovery_code.h) and `wrapped` the
// recovery wrap.
[[nodiscard]] Status unlock_vault_key(std::string_view password, const KdfParams& params, const Bytes& wrapped,
                                      SecureKey& vault_key_out, KeyUse use = KeyUse::Master);
// Change the master password: wraps the same vault key with a KEK from `new_password` and a new
// salt. The data stays as it is; only the header changes. The caller must have checked the old
// password first (unlock_vault_key) before offering this.
// With KeyUse::Recovery it wraps the key under a (new) recovery code instead, for the recovery
// table.
[[nodiscard]] Status rewrap_vault_key(const SecureKey& vault_key, std::string_view new_password,
                                      const KdfCost& cost, KdfParams& params_out, Bytes& wrapped_out,
                                      KeyUse use = KeyUse::Master);

// --- Encrypting records and secrets ---

// Encrypts `size` bytes (a padded body from record_format) with the vault key, a fresh random
// nonce, and associated data binding it to `slot` and `id`. Invalid for an empty or too large
// plaintext. `out` gets the blob (layout above); not secret, it's ciphertext.
[[nodiscard]] Status encrypt_blob(const SecureKey& vault_key, Slot slot, const RecordId& id,
                                  const unsigned char* plaintext, std::size_t size, Bytes& out);
// The reverse, for details (records.body). Damaged if the blob was changed, belongs to another
// record or slot, or the key is wrong; Damaged also for one that is too short or too long;
// UnsupportedVersion for a newer blob version. On failure `out` is left empty.
[[nodiscard]] Status decrypt_blob(const SecureKey& vault_key, Slot slot, const RecordId& id, const Bytes& blob,
                                  Bytes& out);
// The same into a SecretBytes, for a password (secrets.body): the plaintext only ever sits in
// memory that wipes itself.
[[nodiscard]] Status decrypt_secret(const SecureKey& vault_key, Slot slot, const RecordId& id,
                                    const unsigned char* blob, std::size_t blob_size, SecretBytes& out);

}  // namespace vault::core::crypto
