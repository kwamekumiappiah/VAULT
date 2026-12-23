#include "core/crypto.h"

#include <sodium.h>

#include <cstring>
#include <utility>

namespace vault::core::crypto {

// The sizes in crypto.h are written as plain numbers so that header doesn't need sodium.h; here
// the compiler checks they really are libsodium's.
static_assert(kKeySize == crypto_aead_xchacha20poly1305_ietf_KEYBYTES);
static_assert(kNonceSize == crypto_aead_xchacha20poly1305_ietf_NPUBBYTES);
static_assert(kTagSize == crypto_aead_xchacha20poly1305_ietf_ABYTES);
static_assert(kSaltSize == crypto_pwhash_SALTBYTES);
static_assert(kAlgorithmArgon2id13 == crypto_pwhash_ALG_ARGON2ID13);
static_assert(kMinOpsLimit == crypto_pwhash_OPSLIMIT_MIN);
static_assert(kMinMemLimit == crypto_pwhash_MEMLIMIT_MIN);
static_assert(static_cast<unsigned long long>(kMaxOpsLimit) <= crypto_pwhash_OPSLIMIT_MAX);
static_assert(static_cast<unsigned long long>(kMaxMemLimit) <= crypto_pwhash_MEMLIMIT_MAX);
static_assert(kKeySize >= crypto_pwhash_BYTES_MIN && kKeySize <= crypto_pwhash_BYTES_MAX);
static_assert(kMaxPasswordBytes <= crypto_pwhash_PASSWD_MAX);
// The default cost must itself pass validate_kdf_params.
static_assert(crypto_pwhash_OPSLIMIT_MODERATE >= kMinOpsLimit && crypto_pwhash_OPSLIMIT_MODERATE <= kMaxOpsLimit);
static_assert(crypto_pwhash_MEMLIMIT_MODERATE >= kMinMemLimit && crypto_pwhash_MEMLIMIT_MODERATE <= kMaxMemLimit);
static_assert(crypto_pwhash_MEMLIMIT_MODERATE % 1024 == 0);

namespace {

// Associated-data prefixes (see crypto.h): one per purpose, so the two kinds of ciphertext can
// never stand in for each other.
constexpr unsigned char kKeyLabel[8] = {'V', 'A', 'U', 'L', 'T', 'K', 'E', 'Y'};
constexpr unsigned char kRecoveryLabel[8] = {'V', 'A', 'U', 'L', 'T', 'R', 'C', 'V'};
static_assert(sizeof kRecoveryLabel == sizeof kKeyLabel);
constexpr unsigned char kRecordLabel[8] = {'V', 'A', 'U', 'L', 'T', 'R', 'E', 'C'};

constexpr std::size_t kWrapAdSize = sizeof kKeyLabel + 1 + 8 + 8 + 8 + kSaltSize;      // 49
constexpr std::size_t kBlobAdSize = sizeof kRecordLabel + 1 + 1 + kRecordIdSize;      // 26

// Where the parts of a wrapped key / blob start (layouts in crypto.h).
constexpr std::size_t kNonceOffset = 1;
constexpr std::size_t kCipherOffset = 1 + kNonceSize;

// Writes `value` as 8 bytes, lowest byte first, so the bytes are the same on every computer.
unsigned char* put_int64_le(unsigned char* at, std::int64_t value) {
    const auto bits = static_cast<std::uint64_t>(value);
    for (int i = 0; i < 8; ++i) {
        at[i] = static_cast<unsigned char>(bits >> (8 * i));
    }
    return at + 8;
}

// The wrapped key's associated data: everything in the header that decides how the KEK is made.
// Changing any of it (e.g. lowering the cost or swapping the salt) makes unwrapping fail, even in
// cases where the KEK would come out the same.
// The label says which secret the KEK came from (KeyUse); a master wrap keeps M15's exact bytes.
std::array<unsigned char, kWrapAdSize> wrap_ad(const KdfParams& params, KeyUse use) {
    std::array<unsigned char, kWrapAdSize> ad{};
    unsigned char* at = ad.data();
    std::memcpy(at, use == KeyUse::Recovery ? kRecoveryLabel : kKeyLabel, sizeof kKeyLabel);
    at += sizeof kKeyLabel;
    *at++ = kWrapVersion;
    at = put_int64_le(at, params.algorithm);
    at = put_int64_le(at, params.ops_limit);
    at = put_int64_le(at, params.mem_limit);
    std::memcpy(at, params.salt.data(), kSaltSize);
    return ad;
}

// A blob's associated data: which record and which slot it belongs to, in which format.
std::array<unsigned char, kBlobAdSize> blob_ad(Slot slot, const RecordId& id) {
    std::array<unsigned char, kBlobAdSize> ad{};
    unsigned char* at = ad.data();
    std::memcpy(at, kRecordLabel, sizeof kRecordLabel);
    at += sizeof kRecordLabel;
    *at++ = kBlobVersion;
    *at++ = static_cast<unsigned char>(slot);
    std::memcpy(at, id.data(), kRecordIdSize);
    return ad;
}

bool valid_slot(Slot slot) { return slot == Slot::Record || slot == Slot::Secret; }
bool valid_use(KeyUse use) { return use == KeyUse::Master || use == KeyUse::Recovery; }

Status wrong_password_or_damaged() {
    return Status(ErrorCode::WrongPasswordOrDamaged, "Wrong master password, or the vault's key data is damaged");
}

Status damaged() { return Status(ErrorCode::Damaged, "An encrypted item in the vault is damaged"); }

bool password_ok(std::string_view password) {
    return !password.empty() && password.size() <= kMaxPasswordBytes;
}

// Checks a blob's frame and decrypts it into `plaintext` (blob_size - kBlobOverhead bytes, made
// by the caller). Nothing is written to `plaintext` unless the tag matches.
Status open_blob(const SecureKey& vault_key, Slot slot, const RecordId& id, const unsigned char* blob,
                 std::size_t blob_size, unsigned char* plaintext) {
    const auto ad = blob_ad(slot, id);
    const SecureKey::Access key(vault_key);
    const int result = crypto_aead_xchacha20poly1305_ietf_decrypt(
        plaintext, nullptr, nullptr, blob + kCipherOffset, blob_size - kCipherOffset, ad.data(), ad.size(),
        blob + kNonceOffset, key.data());
    return result == 0 ? Status() : damaged();
}

// Checks what can be checked before decrypting. Ok means: a blob of a sane size, our version,
// a usable key and slot.
Status check_blob(const SecureKey& vault_key, Slot slot, const unsigned char* blob, std::size_t blob_size) {
    if (vault_key.empty() || !valid_slot(slot)) {
        return Status(ErrorCode::Invalid, "No key, or an unknown kind of item");
    }
    // At least one byte of plaintext: VAULT never encrypts an empty body.
    if (blob == nullptr || blob_size <= kBlobOverhead || blob_size > kMaxBlobSize) {
        return damaged();
    }
    if (blob[0] != kBlobVersion) {
        if (blob[0] > kBlobVersion) {
            return Status(ErrorCode::UnsupportedVersion, "An item was saved by a newer version of VAULT");
        }
        return damaged();
    }
    return Status();
}

}  // namespace

// Makes and fills new SecureKeys. A friend of SecureKey: the only code that writes key memory.
class KeyWriter {
public:
    // Fresh, writable key memory in `key` (any old key there is wiped first).
    static Status allocate(SecureKey& key) {
        key.wipe();
        // sodium_malloc needs libsodium initialized; sodium_init() is cheap when it already is.
        if (sodium_init() < 0) {
            return Status(ErrorCode::Failed, "The crypto library could not start");
        }
        void* memory = sodium_malloc(kKeySize);
        if (memory == nullptr) {
            return Status(ErrorCode::OutOfMemory, "Not enough memory for a key");
        }
        key.data_ = static_cast<unsigned char*>(memory);
        return Status();
    }
    static unsigned char* data(SecureKey& key) { return key.data_; }
    // Done writing: no access until someone opens an Access.
    static void seal(SecureKey& key) { sodium_mprotect_noaccess(key.data_); }
};

// --- SecureKey ---

SecureKey::~SecureKey() { wipe(); }

SecureKey::SecureKey(SecureKey&& other) noexcept : data_(other.data_) {
    other.data_ = nullptr;
    other.readers_ = 0;
    if (data_ != nullptr) {
        sodium_mprotect_noaccess(data_);  // a moved key always starts locked
    }
}

SecureKey& SecureKey::operator=(SecureKey&& other) noexcept {
    if (this != &other) {
        wipe();
        data_ = other.data_;
        other.data_ = nullptr;
        other.readers_ = 0;
        if (data_ != nullptr) {
            sodium_mprotect_noaccess(data_);
        }
    }
    return *this;
}

void SecureKey::wipe() {
    if (data_ != nullptr) {
        // sodium_free makes the memory writable, overwrites it with zeros, unlocks and frees it.
        sodium_free(data_);
        data_ = nullptr;
    }
    readers_ = 0;
}

bool SecureKey::equals(const SecureKey& other) const {
    if (empty() || other.empty()) {
        return false;
    }
    if (this == &other) {
        return true;
    }
    const Access mine(*this);
    const Access theirs(other);
    return sodium_memcmp(mine.data(), theirs.data(), kKeySize) == 0;
}

Status SecureKey::generate(SecureKey& out) {
    SecureKey fresh;
    if (Status status = KeyWriter::allocate(fresh); !status.ok()) {
        out.wipe();
        return status;
    }
    randombytes_buf(KeyWriter::data(fresh), kKeySize);
    KeyWriter::seal(fresh);
    out = std::move(fresh);
    return Status();
}

SecureKey::Access::Access(const SecureKey& key) : key_(key) {
    if (key_.data_ != nullptr) {
        if (key_.readers_ == 0) {
            sodium_mprotect_readonly(key_.data_);
        }
        ++key_.readers_;
        opened_ = true;
    }
}

SecureKey::Access::~Access() {
    // The checks keep a misuse (the key wiped or moved while this was open) from touching memory
    // that is gone; see the class comment.
    if (opened_ && key_.data_ != nullptr && key_.readers_ > 0) {
        --key_.readers_;
        if (key_.readers_ == 0) {
            sodium_mprotect_noaccess(key_.data_);
        }
    }
}

// --- Key derivation ---

KdfCost default_kdf_cost() {
    return {static_cast<std::int64_t>(crypto_pwhash_OPSLIMIT_MODERATE),
            static_cast<std::int64_t>(crypto_pwhash_MEMLIMIT_MODERATE)};
}

KdfCost minimum_kdf_cost() { return {kMinOpsLimit, kMinMemLimit}; }

Status validate_kdf_params(const KdfParams& params) {
    if (params.algorithm != kAlgorithmArgon2id13) {
        return Status(ErrorCode::BadParameters, "The vault uses an unknown key-derivation method");
    }
    if (params.ops_limit < kMinOpsLimit || params.ops_limit > kMaxOpsLimit || params.mem_limit < kMinMemLimit ||
        params.mem_limit > kMaxMemLimit || params.mem_limit % 1024 != 0) {
        return Status(ErrorCode::BadParameters, "The vault's key-derivation settings are out of range");
    }
    return Status();
}

Status new_kdf_params(const KdfCost& cost, KdfParams& out) {
    KdfParams params;
    params.ops_limit = cost.ops_limit;
    params.mem_limit = cost.mem_limit;
    if (Status status = validate_kdf_params(params); !status.ok()) {
        return status;
    }
    if (sodium_init() < 0) {
        return Status(ErrorCode::Failed, "The crypto library could not start");
    }
    randombytes_buf(params.salt.data(), params.salt.size());
    out = params;
    return Status();
}

Status derive_kek(std::string_view password, const KdfParams& params, SecureKey& out) {
    out.wipe();
    // Bounds first, before any memory or time is spent.
    if (Status status = validate_kdf_params(params); !status.ok()) {
        return status;
    }
    if (!password_ok(password)) {
        return Status(ErrorCode::Invalid, "The master password is empty or too long");
    }
    SecureKey kek;
    if (Status status = KeyWriter::allocate(kek); !status.ok()) {
        return status;
    }
    // Argon2id writes the 32 key bytes straight into the protected memory. Its own working memory
    // (mem_limit bytes) is wiped by libsodium before it is freed.
    const int result = crypto_pwhash(KeyWriter::data(kek), kKeySize, password.data(), password.size(),
                                     params.salt.data(), static_cast<unsigned long long>(params.ops_limit),
                                     static_cast<std::size_t>(params.mem_limit), crypto_pwhash_ALG_ARGON2ID13);
    if (result != 0) {
        // libsodium's only documented reason: it couldn't get the memory.
        return Status(ErrorCode::OutOfMemory, "Not enough memory to check the master password");
    }
    KeyWriter::seal(kek);
    out = std::move(kek);
    return Status();
}

// --- Wrapping ---

Status wrap_vault_key(const SecureKey& kek, const KdfParams& params, const SecureKey& vault_key, Bytes& out,
                      KeyUse use) {
    if (kek.empty() || vault_key.empty() || !valid_use(use)) {
        return Status(ErrorCode::Invalid, "A key is missing");
    }
    if (Status status = validate_kdf_params(params); !status.ok()) {
        return status;
    }
    const auto ad = wrap_ad(params, use);
    Bytes wrapped(kWrappedKeySize);
    wrapped[0] = kWrapVersion;
    randombytes_buf(wrapped.data() + kNonceOffset, kNonceSize);
    {
        const SecureKey::Access kek_bytes(kek);
        const SecureKey::Access key_bytes(vault_key);
        // Writes the 32 encrypted bytes followed by the 16-byte tag, from offset 25.
        crypto_aead_xchacha20poly1305_ietf_encrypt(wrapped.data() + kCipherOffset, nullptr, key_bytes.data(), kKeySize,
                                                   ad.data(), ad.size(), nullptr, wrapped.data() + kNonceOffset,
                                                   kek_bytes.data());
    }
    out = std::move(wrapped);
    return Status();
}

Status unwrap_vault_key(const SecureKey& kek, const KdfParams& params, const Bytes& wrapped, SecureKey& out,
                        KeyUse use) {
    out.wipe();
    if (kek.empty() || !valid_use(use)) {
        return Status(ErrorCode::Invalid, "A key is missing");
    }
    if (Status status = validate_kdf_params(params); !status.ok()) {
        return status;
    }
    // A wrong size or version is reported exactly like a wrong password: from the outside, a
    // damaged key and a wrong password must look the same.
    if (wrapped.size() != kWrappedKeySize || wrapped[0] != kWrapVersion) {
        return wrong_password_or_damaged();
    }
    SecureKey key;
    if (Status status = KeyWriter::allocate(key); !status.ok()) {
        return status;
    }
    const auto ad = wrap_ad(params, use);
    int result = 0;
    {
        const SecureKey::Access kek_bytes(kek);
        // Decrypts straight into protected memory; on a tag mismatch nothing usable is written,
        // and `key` is wiped and freed when it goes out of scope.
        result = crypto_aead_xchacha20poly1305_ietf_decrypt(
            KeyWriter::data(key), nullptr, nullptr, wrapped.data() + kCipherOffset, kKeySize + kTagSize, ad.data(),
            ad.size(), wrapped.data() + kNonceOffset, kek_bytes.data());
    }
    if (result != 0) {
        return wrong_password_or_damaged();
    }
    KeyWriter::seal(key);
    out = std::move(key);
    return Status();
}

// --- Whole steps ---

Status create_vault_key(std::string_view password, const KdfCost& cost, KdfParams& params_out, Bytes& wrapped_out,
                        SecureKey& vault_key_out) {
    KdfParams params;
    if (Status status = new_kdf_params(cost, params); !status.ok()) {
        return status;
    }
    SecureKey kek;
    if (Status status = derive_kek(password, params, kek); !status.ok()) {
        return status;
    }
    SecureKey vault_key;
    if (Status status = SecureKey::generate(vault_key); !status.ok()) {
        return status;
    }
    Bytes wrapped;
    const Status wrap_status = wrap_vault_key(kek, params, vault_key, wrapped);
    kek.wipe();  // the KEK's only job is done
    if (!wrap_status.ok()) {
        return wrap_status;
    }
    params_out = params;
    wrapped_out = std::move(wrapped);
    vault_key_out = std::move(vault_key);
    return Status();
}

Status unlock_vault_key(std::string_view password, const KdfParams& params, const Bytes& wrapped,
                        SecureKey& vault_key_out, KeyUse use) {
    vault_key_out.wipe();
    SecureKey kek;
    // derive_kek checks the settings before running Argon2id.
    if (Status status = derive_kek(password, params, kek); !status.ok()) {
        return status;
    }
    SecureKey vault_key;
    const Status unwrap_status = unwrap_vault_key(kek, params, wrapped, vault_key, use);
    kek.wipe();
    if (!unwrap_status.ok()) {
        return unwrap_status;
    }
    vault_key_out = std::move(vault_key);
    return Status();
}

Status rewrap_vault_key(const SecureKey& vault_key, std::string_view new_password, const KdfCost& cost,
                        KdfParams& params_out, Bytes& wrapped_out, KeyUse use) {
    if (vault_key.empty()) {
        return Status(ErrorCode::Invalid, "A key is missing");
    }
    KdfParams params;
    if (Status status = new_kdf_params(cost, params); !status.ok()) {  // a new salt, too
        return status;
    }
    SecureKey kek;
    if (Status status = derive_kek(new_password, params, kek); !status.ok()) {
        return status;
    }
    Bytes wrapped;
    const Status wrap_status = wrap_vault_key(kek, params, vault_key, wrapped, use);
    kek.wipe();
    if (!wrap_status.ok()) {
        return wrap_status;
    }
    params_out = params;
    wrapped_out = std::move(wrapped);
    return Status();
}

// --- Records and secrets ---

Status encrypt_blob(const SecureKey& vault_key, Slot slot, const RecordId& id, const unsigned char* plaintext,
                    std::size_t size, Bytes& out) {
    if (vault_key.empty() || !valid_slot(slot)) {
        return Status(ErrorCode::Invalid, "No key, or an unknown kind of item");
    }
    if (plaintext == nullptr || size == 0 || size > kMaxPlaintextSize) {
        return Status(ErrorCode::Invalid, "An item to encrypt is empty or too large");
    }
    const auto ad = blob_ad(slot, id);
    Bytes blob(size + kBlobOverhead);
    blob[0] = kBlobVersion;
    // A fresh random nonce for every encryption, never a counter: VAULT keeps no state that could
    // go back in time (a restored backup, two copies of the file), and 24 random bytes never repeat.
    randombytes_buf(blob.data() + kNonceOffset, kNonceSize);
    {
        const SecureKey::Access key(vault_key);
        crypto_aead_xchacha20poly1305_ietf_encrypt(blob.data() + kCipherOffset, nullptr, plaintext, size, ad.data(),
                                                   ad.size(), nullptr, blob.data() + kNonceOffset, key.data());
    }
    out = std::move(blob);
    return Status();
}

Status decrypt_blob(const SecureKey& vault_key, Slot slot, const RecordId& id, const Bytes& blob, Bytes& out) {
    if (&out == &blob) {
        return Status(ErrorCode::Invalid, "Decrypting into the encrypted item itself");
    }
    wipe_bytes(out);  // whatever was there before may have been a decrypted record
    if (Status status = check_blob(vault_key, slot, blob.data(), blob.size()); !status.ok()) {
        return status;
    }
    Bytes plaintext(blob.size() - kBlobOverhead);
    if (Status status = open_blob(vault_key, slot, id, blob.data(), blob.size(), plaintext.data()); !status.ok()) {
        wipe_bytes(plaintext);
        return status;
    }
    out = std::move(plaintext);
    return Status();
}

Status decrypt_secret(const SecureKey& vault_key, Slot slot, const RecordId& id, const unsigned char* blob,
                      std::size_t blob_size, SecretBytes& out) {
    out.clear();
    if (Status status = check_blob(vault_key, slot, blob, blob_size); !status.ok()) {
        return status;
    }
    // Sized once and filled in place: the password never sits in memory that is freed unwiped.
    SecretBytes plaintext(blob_size - kBlobOverhead);
    if (Status status = open_blob(vault_key, slot, id, blob, blob_size, plaintext.data()); !status.ok()) {
        return status;  // `plaintext` wipes itself
    }
    out = std::move(plaintext);
    return Status();
}

}  // namespace vault::core::crypto
