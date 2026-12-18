// Crypto (M15): key derivation, the wrapped vault key, encrypted blobs, protected key memory and
// an encrypted vault file end to end. All passwords and data are synthetic.
//
// Argon2id runs at libsodium's minimum cost here (minimum_kdf_cost) so the test stays fast; real
// vaults use default_kdf_cost().
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <string>
#include <vector>

#include "check.h"
#include "core/crypto.h"
#include "core/init.h"
#include "core/record_format.h"
#include "core/storage.h"
#include "core/vault_file.h"

namespace fs = std::filesystem;
using namespace vault::core;
using namespace vault::core::crypto;
using vault::core::storage::Database;

namespace {

const std::string kPassword = "Synthetic-Harbor-Maple-Comet-83";
const std::string kOtherPassword = "Synthetic-Harbor-Maple-Comet-84";

// A fresh folder under the system's temp folder with a random name; removed when the test ends.
class TempDir {
public:
    TempDir() {
        const storage::RecordId random = storage::new_record_id();
        std::string name = "vault-crypto-test-";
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

bool contains(const std::vector<unsigned char>& haystack, const std::string& needle) {
    return std::search(haystack.begin(), haystack.end(), needle.begin(), needle.end()) != haystack.end();
}

KdfParams test_params() {
    KdfParams params;
    const Status status = new_kdf_params(minimum_kdf_cost(), params);
    CHECK(status.ok());
    return params;
}

SecureKey derive(const std::string& password, const KdfParams& params) {
    SecureKey key;
    CHECK(derive_kek(password, params, key).ok());
    return key;
}

Entry synthetic_entry() {
    Entry e;
    e.id = 7;
    e.title = "Synthflix Streaming";
    e.username = "orbit_tester_19";
    e.url = "https://synthflix.example";
    e.notes = "Backup codes kept elsewhere";
    e.created_at = 1700000000;
    e.updated_at = 1700000500;
    return e;
}

const std::string kSecretPassword = "Quartz-Lagoon-Velvet-Tiger-52";

RecordId random_id() { return storage::new_record_id(); }

}  // namespace

int main() {
    CHECK(initialize());

    // --- Settings: bounds and defaults ---
    {
        const KdfCost def = default_kdf_cost();
        CHECK(def.ops_limit >= 3);                      // at least libsodium's MODERATE
        CHECK(def.mem_limit >= 256LL * 1024 * 1024);
        KdfParams params;
        params.ops_limit = def.ops_limit;
        params.mem_limit = def.mem_limit;
        CHECK(validate_kdf_params(params).ok());

        const KdfParams good = test_params();
        CHECK(validate_kdf_params(good).ok());
        CHECK(good.algorithm == kAlgorithmArgon2id13);

        auto refused = [&](auto change) {
            KdfParams p = good;
            change(p);
            return validate_kdf_params(p).code() == ErrorCode::BadParameters;
        };
        CHECK(refused([](KdfParams& p) { p.algorithm = 1; }));  // Argon2i: not accepted
        CHECK(refused([](KdfParams& p) { p.algorithm = 0; }));
        CHECK(refused([](KdfParams& p) { p.algorithm = 3; }));
        CHECK(refused([](KdfParams& p) { p.ops_limit = 0; }));
        CHECK(refused([](KdfParams& p) { p.ops_limit = -1; }));
        CHECK(refused([](KdfParams& p) { p.ops_limit = kMaxOpsLimit + 1; }));
        CHECK(refused([](KdfParams& p) { p.ops_limit = INT64_MAX; }));
        CHECK(refused([](KdfParams& p) { p.mem_limit = kMinMemLimit - 1024; }));
        CHECK(refused([](KdfParams& p) { p.mem_limit = kMinMemLimit + 1; }));  // not whole KiB
        CHECK(refused([](KdfParams& p) { p.mem_limit = kMaxMemLimit + 1024; }));
        CHECK(refused([](KdfParams& p) { p.mem_limit = -8192; }));
        CHECK(refused([](KdfParams& p) { p.mem_limit = INT64_MIN; }));
        CHECK(!refused([](KdfParams& p) { p.ops_limit = kMaxOpsLimit; }));
        CHECK(!refused([](KdfParams& p) { p.mem_limit = kMaxMemLimit; }));

        // new_kdf_params refuses a bad cost, and draws a new salt every time.
        KdfParams out;
        CHECK(new_kdf_params({0, kMinMemLimit}, out).code() == ErrorCode::BadParameters);
        CHECK(new_kdf_params({1, 100}, out).code() == ErrorCode::BadParameters);
        const KdfParams a = test_params();
        const KdfParams b = test_params();
        CHECK(a.salt != b.salt);
        CHECK(a.salt != Salt{});
    }

    // --- Key derivation ---
    {
        const KdfParams params = test_params();
        const SecureKey k1 = derive(kPassword, params);
        const SecureKey k2 = derive(kPassword, params);
        CHECK(!k1.empty());
        CHECK(k1.equals(k2));  // same input, same KEK

        KdfParams other_salt = params;
        other_salt.salt[0] ^= 0x01;
        CHECK(!k1.equals(derive(kPassword, other_salt)));
        CHECK(!k1.equals(derive(kOtherPassword, params)));
        KdfParams more_ops = params;
        more_ops.ops_limit = 2;
        CHECK(!k1.equals(derive(kPassword, more_ops)));
        KdfParams more_mem = params;
        more_mem.mem_limit = kMinMemLimit * 2;
        CHECK(!k1.equals(derive(kPassword, more_mem)));

        // Empty or absurdly long passwords are refused; the longest allowed works.
        SecureKey key;
        CHECK(derive_kek("", params, key).code() == ErrorCode::Invalid);
        CHECK(key.empty());
        CHECK(derive_kek(std::string(kMaxPasswordBytes + 1, 'x'), params, key).code() == ErrorCode::Invalid);
        CHECK(derive_kek(std::string(kMaxPasswordBytes, 'x'), params, key).ok());
        // Bad settings are refused before any work, and leave `out` empty.
        KdfParams bad = params;
        bad.ops_limit = 0;
        CHECK(derive_kek(kPassword, bad, key).code() == ErrorCode::BadParameters);
        CHECK(key.empty());
        // Bytes are bytes: a password with a zero byte in the middle is not cut short.
        const std::string with_zero("ab\0cd-synthetic", 15);
        CHECK(!derive("ab", params).equals(derive(with_zero, params)));
    }

    // --- SecureKey ---
    {
        SecureKey empty;
        CHECK(empty.empty());
        CHECK(!empty.in_use());
        CHECK(!empty.equals(empty));  // nothing to compare
        {
            const SecureKey::Access access(empty);
            CHECK(access.data() == nullptr);
            CHECK(!empty.in_use());
        }

        SecureKey a;
        CHECK(SecureKey::generate(a).ok());
        SecureKey b;
        CHECK(SecureKey::generate(b).ok());
        CHECK(!a.empty() && !b.empty());
        CHECK(a.equals(a));
        CHECK(!a.equals(b));  // two random keys

        // Access: readable only inside the scope (in_use), nested access counts.
        CHECK(!a.in_use());
        {
            const SecureKey::Access outer(a);
            CHECK(outer.data() != nullptr);
            CHECK(SecureKey::Access::size() == kKeySize);
            CHECK(a.in_use());
            {
                const SecureKey::Access inner(a);
                CHECK(inner.data() == outer.data());
                CHECK(a.in_use());
            }
            CHECK(a.in_use());  // the outer one is still open
            // Reading while open: not all zero (a random key never is, in practice).
            bool any_nonzero = false;
            for (std::size_t i = 0; i < kKeySize; ++i) {
                any_nonzero = any_nonzero || outer.data()[i] != 0;
            }
            CHECK(any_nonzero);
        }
        CHECK(!a.in_use());

        // Moving keeps the bytes and leaves the source empty.
        const KdfParams params = test_params();
        SecureKey k1 = derive(kPassword, params);
        const SecureKey reference = derive(kPassword, params);
        SecureKey moved(std::move(k1));
        CHECK(k1.empty());  // NOLINT: checking the moved-from state on purpose
        CHECK(moved.equals(reference));
        SecureKey assigned;
        CHECK(SecureKey::generate(assigned).ok());
        assigned = std::move(moved);  // the old random key is wiped, the derived one moves in
        CHECK(moved.empty());         // NOLINT
        CHECK(assigned.equals(reference));

        // Misuse doesn't crash: moving or wiping while an Access is open.
        {
            SecureKey c;
            CHECK(SecureKey::generate(c).ok());
            const SecureKey::Access access(c);
            SecureKey d(std::move(c));
            CHECK(!d.in_use());  // the moved key starts locked
            CHECK(access.data() == nullptr);
        }
        {
            SecureKey e;
            CHECK(SecureKey::generate(e).ok());
            const SecureKey::Access access(e);
            e.wipe();
            CHECK(e.empty());
            CHECK(!e.in_use());
        }

        // wipe(): empty afterwards, twice is fine.
        b.wipe();
        CHECK(b.empty());
        b.wipe();
        CHECK(b.empty());
        // generate() over an existing key replaces it.
        SecureKey g = derive(kPassword, params);
        CHECK(g.equals(reference));
        CHECK(SecureKey::generate(g).ok());
        CHECK(!g.empty());
        CHECK(!g.equals(reference));
    }

    // --- Wrapping the vault key ---
    {
        const KdfParams params = test_params();
        const SecureKey kek = derive(kPassword, params);
        SecureKey vault_key;
        CHECK(SecureKey::generate(vault_key).ok());

        Bytes wrapped;
        CHECK(wrap_vault_key(kek, params, vault_key, wrapped).ok());
        CHECK(wrapped.size() == kWrappedKeySize);
        CHECK(wrapped.size() == 73);
        CHECK(wrapped[0] == kWrapVersion);
        Bytes wrapped_again;
        CHECK(wrap_vault_key(kek, params, vault_key, wrapped_again).ok());
        CHECK(wrapped != wrapped_again);  // a fresh nonce each time

        SecureKey unwrapped;
        CHECK(unwrap_vault_key(kek, params, wrapped, unwrapped).ok());
        CHECK(unwrapped.equals(vault_key));

        // Missing keys.
        const SecureKey none;
        Bytes out;
        CHECK(wrap_vault_key(none, params, vault_key, out).code() == ErrorCode::Invalid);
        CHECK(wrap_vault_key(kek, params, none, out).code() == ErrorCode::Invalid);
        CHECK(unwrap_vault_key(none, params, wrapped, unwrapped).code() == ErrorCode::Invalid);
        CHECK(unwrapped.empty());

        // A wrong KEK.
        const SecureKey wrong_kek = derive(kOtherPassword, params);
        CHECK(unwrap_vault_key(wrong_kek, params, wrapped, unwrapped).code() == ErrorCode::WrongPasswordOrDamaged);
        CHECK(unwrapped.empty());

        // Every single flipped bit of the wrapped key fails, the same way as a wrong password.
        int flips_failed = 0;
        for (std::size_t i = 0; i < wrapped.size(); ++i) {
            for (int bit = 0; bit < 8; ++bit) {
                Bytes changed = wrapped;
                changed[i] ^= static_cast<unsigned char>(1u << bit);
                SecureKey k;
                if (unwrap_vault_key(kek, params, changed, k).code() == ErrorCode::WrongPasswordOrDamaged &&
                    k.empty()) {
                    ++flips_failed;
                }
            }
        }
        CHECK(flips_failed == static_cast<int>(wrapped.size() * 8));

        // Truncated and oversized: refused, same code.
        bool sizes_refused = true;
        for (std::size_t size = 0; size < wrapped.size(); ++size) {
            const Bytes cut(wrapped.begin(), wrapped.begin() + static_cast<std::ptrdiff_t>(size));
            SecureKey k;
            sizes_refused = sizes_refused &&
                            unwrap_vault_key(kek, params, cut, k).code() == ErrorCode::WrongPasswordOrDamaged;
        }
        CHECK(sizes_refused);
        Bytes longer = wrapped;
        longer.push_back(0);
        CHECK(unwrap_vault_key(kek, params, longer, unwrapped).code() == ErrorCode::WrongPasswordOrDamaged);
        CHECK(unwrap_vault_key(kek, params, Bytes(500, 1), unwrapped).code() == ErrorCode::WrongPasswordOrDamaged);

        // The associated data: with the *right* KEK, any change to the settings still fails.
        // (8192 vs 9216 bytes of memory, or another salt, would give a different KEK anyway; this
        // shows the header can't be edited even where the derived key happened to match.)
        auto with_right_kek_fails = [&](auto change) {
            KdfParams p = params;
            change(p);
            SecureKey k;
            return unwrap_vault_key(kek, p, wrapped, k).code() == ErrorCode::WrongPasswordOrDamaged;
        };
        CHECK(with_right_kek_fails([](KdfParams& p) { p.ops_limit = 2; }));
        CHECK(with_right_kek_fails([](KdfParams& p) { p.mem_limit += 1024; }));
        CHECK(with_right_kek_fails([](KdfParams& p) { p.salt[5] ^= 0x80; }));
        // An unknown algorithm is refused as a bad setting before anything else.
        KdfParams argon2i = params;
        argon2i.algorithm = 1;
        CHECK(unwrap_vault_key(kek, argon2i, wrapped, unwrapped).code() == ErrorCode::BadParameters);
    }

    // --- Whole steps: create, unlock, flipped header bits, re-wrap ---
    {
        KdfParams params;
        Bytes wrapped;
        SecureKey vault_key;
        CHECK(create_vault_key(kPassword, minimum_kdf_cost(), params, wrapped, vault_key).ok());
        CHECK(!vault_key.empty());
        CHECK(validate_kdf_params(params).ok());
        CHECK(wrapped.size() == kWrappedKeySize);

        SecureKey unlocked;
        CHECK(unlock_vault_key(kPassword, params, wrapped, unlocked).ok());
        CHECK(unlocked.equals(vault_key));
        CHECK(unlock_vault_key(kOtherPassword, params, wrapped, unlocked).code() ==
              ErrorCode::WrongPasswordOrDamaged);
        CHECK(unlocked.empty());
        CHECK(unlock_vault_key("", params, wrapped, unlocked).code() == ErrorCode::Invalid);
        // One letter different, and a case change.
        CHECK(!unlock_vault_key("synthetic-Harbor-Maple-Comet-83", params, wrapped, unlocked).ok());

        // Two vaults with the same password: different salts, different vault keys.
        KdfParams params2;
        Bytes wrapped2;
        SecureKey vault_key2;
        CHECK(create_vault_key(kPassword, minimum_kdf_cost(), params2, wrapped2, vault_key2).ok());
        CHECK(params.salt != params2.salt);
        CHECK(!vault_key.equals(vault_key2));
        // Each wrapped key only opens with its own header.
        CHECK(!unlock_vault_key(kPassword, params2, wrapped, unlocked).ok());

        // Any flipped bit of the salt or of a header number fails (with the right password).
        // Memory bits from 20 up are skipped: they would ask Argon2id for up to 1 GiB per try,
        // and the lower bits already show memory is bound; ops bits that leave the legal range
        // are refused as BadParameters, which still fails.
        int tried = 0;
        int failed = 0;
        auto try_params = [&](const KdfParams& p) {
            ++tried;
            SecureKey k;
            if (!unlock_vault_key(kPassword, p, wrapped, k).ok() && k.empty()) {
                ++failed;
            }
        };
        for (std::size_t i = 0; i < kSaltSize; ++i) {
            for (int bit = 0; bit < 8; ++bit) {
                KdfParams p = params;
                p.salt[i] ^= static_cast<unsigned char>(1u << bit);
                try_params(p);
            }
        }
        for (int bit = 0; bit < 64; ++bit) {
            KdfParams p = params;
            p.algorithm ^= static_cast<std::int64_t>(std::uint64_t{1} << bit);
            try_params(p);
            p = params;
            p.ops_limit ^= static_cast<std::int64_t>(std::uint64_t{1} << bit);
            try_params(p);
            if (bit < 20 || bit >= 31) {
                p = params;
                p.mem_limit ^= static_cast<std::int64_t>(std::uint64_t{1} << bit);
                try_params(p);
            }
        }
        CHECK(tried > 0);
        CHECK(failed == tried);

        // Re-wrap with a new password: new salt, old password fails, new works, same vault key.
        KdfParams new_params;
        Bytes new_wrapped;
        CHECK(rewrap_vault_key(vault_key, kOtherPassword, minimum_kdf_cost(), new_params, new_wrapped).ok());
        CHECK(new_params.salt != params.salt);
        CHECK(new_wrapped != wrapped);
        CHECK(unlock_vault_key(kPassword, new_params, new_wrapped, unlocked).code() ==
              ErrorCode::WrongPasswordOrDamaged);
        CHECK(unlock_vault_key(kOtherPassword, new_params, new_wrapped, unlocked).ok());
        CHECK(unlocked.equals(vault_key));
        // The old header still opens with the old password (until it is replaced in the file).
        CHECK(unlock_vault_key(kPassword, params, wrapped, unlocked).ok());
        // Re-wrap needs a key and a usable password.
        const SecureKey none;
        CHECK(rewrap_vault_key(none, kOtherPassword, minimum_kdf_cost(), new_params, new_wrapped).code() ==
              ErrorCode::Invalid);
        CHECK(rewrap_vault_key(vault_key, "", minimum_kdf_cost(), new_params, new_wrapped).code() ==
              ErrorCode::Invalid);
    }

    // --- Encrypting records and secrets ---
    {
        SecureKey vault_key;
        CHECK(SecureKey::generate(vault_key).ok());
        SecureKey other_key;
        CHECK(SecureKey::generate(other_key).ok());
        const RecordId id = random_id();
        const RecordId other_id = random_id();

        const std::optional<Bytes> details = record::encode_credential(synthetic_entry(), 3);
        CHECK(details.has_value());
        const Bytes body = details.value_or(Bytes{});
        CHECK(body.size() % record::kPaddingBlock == 0);

        Bytes blob;
        CHECK(encrypt_blob(vault_key, Slot::Record, id, body.data(), body.size(), blob).ok());
        CHECK(blob.size() == body.size() + kBlobOverhead);
        CHECK(blob[0] == kBlobVersion);
        CHECK(!contains(blob, "Synthflix"));

        Bytes plain;
        CHECK(decrypt_blob(vault_key, Slot::Record, id, blob, plain).ok());
        CHECK(plain == body);
        const std::optional<record::CredentialRecord> decoded = record::decode_credential(plain);
        CHECK(decoded.has_value());
        CHECK(decoded && decoded->entry.title == "Synthflix Streaming" && decoded->position == 3);

        // The same plaintext twice: different blobs (fresh nonce).
        Bytes blob2;
        CHECK(encrypt_blob(vault_key, Slot::Record, id, body.data(), body.size(), blob2).ok());
        CHECK(blob2 != blob);
        CHECK(!std::equal(blob.begin() + 1, blob.begin() + 25, blob2.begin() + 1));  // the nonces differ

        // Wrong place, wrong slot, wrong key: all Damaged, and `out` stays empty.
        CHECK(decrypt_blob(vault_key, Slot::Record, other_id, blob, plain).code() == ErrorCode::Damaged);
        CHECK(plain.empty());
        CHECK(decrypt_blob(vault_key, Slot::Secret, id, blob, plain).code() == ErrorCode::Damaged);
        CHECK(decrypt_blob(other_key, Slot::Record, id, blob, plain).code() == ErrorCode::Damaged);
        SecretBytes secret_out;
        CHECK(decrypt_secret(vault_key, Slot::Secret, id, blob.data(), blob.size(), secret_out).code() ==
              ErrorCode::Damaged);
        CHECK(secret_out.empty());

        // Every possible change of every single byte fails.
        int changes = 0;
        int changes_failed = 0;
        for (std::size_t i = 0; i < blob.size(); ++i) {
            for (int delta = 1; delta < 256; ++delta) {
                Bytes changed = blob;
                changed[i] = static_cast<unsigned char>(changed[i] ^ delta);
                ++changes;
                Bytes out;
                if (!decrypt_blob(vault_key, Slot::Record, id, changed, out).ok() && out.empty()) {
                    ++changes_failed;
                }
            }
        }
        CHECK(changes == static_cast<int>(blob.size() * 255));
        CHECK(changes_failed == changes);

        // A newer version byte says so; version 0 is just damaged.
        Bytes newer = blob;
        newer[0] = 2;
        CHECK(decrypt_blob(vault_key, Slot::Record, id, newer, plain).code() == ErrorCode::UnsupportedVersion);
        newer[0] = 0;
        CHECK(decrypt_blob(vault_key, Slot::Record, id, newer, plain).code() == ErrorCode::Damaged);

        // Every truncation, and one byte too many.
        bool truncations_fail = true;
        for (std::size_t size = 0; size < blob.size(); ++size) {
            const Bytes cut(blob.begin(), blob.begin() + static_cast<std::ptrdiff_t>(size));
            Bytes out;
            truncations_fail = truncations_fail && !decrypt_blob(vault_key, Slot::Record, id, cut, out).ok();
        }
        CHECK(truncations_fail);
        Bytes extended = blob;
        extended.push_back(0);
        CHECK(!decrypt_blob(vault_key, Slot::Record, id, extended, plain).ok());

        // Bad arguments.
        const SecureKey none;
        Bytes out;
        CHECK(encrypt_blob(none, Slot::Record, id, body.data(), body.size(), out).code() == ErrorCode::Invalid);
        CHECK(encrypt_blob(vault_key, Slot::Record, id, body.data(), 0, out).code() == ErrorCode::Invalid);
        CHECK(encrypt_blob(vault_key, Slot::Record, id, nullptr, 10, out).code() == ErrorCode::Invalid);
        CHECK(encrypt_blob(vault_key, static_cast<Slot>(7), id, body.data(), body.size(), out).code() ==
              ErrorCode::Invalid);
        const Bytes biggest(kMaxPlaintextSize, 0x41);
        CHECK(encrypt_blob(vault_key, Slot::Record, id, biggest.data(), biggest.size(), out).ok());
        CHECK(out.size() == kMaxBlobSize);
        CHECK(decrypt_blob(vault_key, Slot::Record, id, out, plain).ok());
        CHECK(plain == biggest);
        const Bytes too_big(kMaxPlaintextSize + 1, 0x41);
        CHECK(encrypt_blob(vault_key, Slot::Record, id, too_big.data(), too_big.size(), out).code() ==
              ErrorCode::Invalid);
        CHECK(decrypt_blob(none, Slot::Record, id, blob, plain).code() == ErrorCode::Invalid);
        CHECK(decrypt_blob(vault_key, static_cast<Slot>(0), id, blob, plain).code() == ErrorCode::Invalid);
        Bytes self = blob;
        CHECK(decrypt_blob(vault_key, Slot::Record, id, self, self).code() == ErrorCode::Invalid);
        CHECK(self == blob);  // left alone

        // The password slot, with a real password body.
        std::optional<SecretBytes> password_body = record::encode_password(kSecretPassword);
        CHECK(password_body.has_value());
        if (password_body) {
            Bytes secret_blob;
            CHECK(encrypt_blob(vault_key, Slot::Secret, id, password_body->data(), password_body->size(), secret_blob)
                      .ok());
            CHECK(!contains(secret_blob, kSecretPassword));
            SecretBytes decrypted;
            CHECK(decrypt_secret(vault_key, Slot::Secret, id, secret_blob.data(), secret_blob.size(), decrypted).ok());
            CHECK(decrypted.buffer() == password_body->buffer());
            std::string password;
            CHECK(record::decode_password(decrypted, password));
            CHECK(password == kSecretPassword);
            wipe_secret(password);
            // A password blob in the details slot, or under another id: refused.
            CHECK(decrypt_blob(vault_key, Slot::Record, id, secret_blob, plain).code() == ErrorCode::Damaged);
            CHECK(decrypt_secret(vault_key, Slot::Secret, other_id, secret_blob.data(), secret_blob.size(), decrypted)
                      .code() == ErrorCode::Damaged);
            CHECK(decrypted.empty());
            CHECK(decrypt_secret(vault_key, Slot::Secret, id, nullptr, 0, decrypted).code() == ErrorCode::Damaged);
        }

        // Garbage: random blobs (fixed seed, so a failure can be repeated) of every kind of size,
        // half of them with a valid version byte. None decrypts, none crashes.
        std::mt19937 random(20261218);
        int garbage_refused = 0;
        const int kGarbageRounds = 3000;
        for (int round = 0; round < kGarbageRounds; ++round) {
            std::uniform_int_distribution<int> size_pick(0, 700);
            Bytes garbage(static_cast<std::size_t>(size_pick(random)));
            for (unsigned char& byte : garbage) {
                byte = static_cast<unsigned char>(random() & 0xFF);
            }
            if (!garbage.empty() && round % 2 == 0) {
                garbage[0] = kBlobVersion;
            }
            Bytes out_details;
            SecretBytes out_secret;
            const bool details_refused = !decrypt_blob(vault_key, Slot::Record, id, garbage, out_details).ok();
            const bool secret_refused =
                !decrypt_secret(vault_key, Slot::Secret, id, garbage.data(), garbage.size(), out_secret).ok();
            if (details_refused && secret_refused && out_details.empty() && out_secret.empty()) {
                ++garbage_refused;
            }
        }
        CHECK(garbage_refused == kGarbageRounds);
    }

    // --- End to end: an encrypted vault file ---
    {
        TempDir dir;
        CHECK(dir.created());
        const fs::path path = dir.file("vault.db");
        const RecordId credential_id = random_id();
        const RecordId category_id = random_id();
        const Entry entry = synthetic_entry();
        const Category category{4, "Synthetic Streaming Shelf", "tv"};

        KdfParams params;
        Bytes wrapped;
        {
            Database db;
            CHECK(Database::create(path, db).ok());

            // A new vault has no keys yet: refused before any Argon2id work.
            KdfParams none_params;
            Bytes none_wrapped;
            CHECK(vault_file::read_key_header(db, none_params, none_wrapped).code() == ErrorCode::BadParameters);

            SecureKey vault_key;
            CHECK(create_vault_key(kPassword, minimum_kdf_cost(), params, wrapped, vault_key).ok());
            CHECK(vault_file::write_key_header(db, params, wrapped).ok());
            CHECK(vault_file::write_key_header(db, params, Bytes(10, 0)).code() == ErrorCode::Invalid);

            const Bytes details = record::encode_credential(entry, 0).value_or(Bytes{});
            CHECK(vault_file::put_record(db, vault_key, credential_id, details).ok());
            const Bytes category_body = record::encode_category(category, 0).value_or(Bytes{});
            CHECK(vault_file::put_record(db, vault_key, category_id, category_body).ok());
            std::optional<SecretBytes> password_body = record::encode_password(kSecretPassword);
            CHECK(password_body.has_value());
            if (password_body) {
                CHECK(vault_file::put_secret(db, vault_key, credential_id, *password_body).ok());
                // A secret needs its record.
                const crypto::Status orphan = vault_file::put_secret(db, vault_key, random_id(), *password_body);
                CHECK(orphan.code() == ErrorCode::Storage);
                CHECK(orphan.storage_code() == static_cast<int>(storage::ErrorCode::NotFound));
            }
            db.close();
        }

        // Nothing typed is in the file in readable form.
        const std::vector<unsigned char> raw = read_file(path);
        CHECK(raw.size() > 0);
        CHECK(!contains(raw, entry.title));
        CHECK(!contains(raw, "Synthflix"));
        CHECK(!contains(raw, entry.username));
        CHECK(!contains(raw, "synthflix.example"));
        CHECK(!contains(raw, entry.notes));
        CHECK(!contains(raw, category.name));
        CHECK(!contains(raw, kSecretPassword));
        CHECK(!contains(raw, kPassword));

        // Reopen and unlock.
        {
            Database db;
            CHECK(Database::open(path, db).ok());
            KdfParams read_params;
            Bytes read_wrapped;
            CHECK(vault_file::read_key_header(db, read_params, read_wrapped).ok());
            CHECK(read_params.salt == params.salt && read_params.ops_limit == params.ops_limit &&
                  read_params.mem_limit == params.mem_limit && read_params.algorithm == params.algorithm);
            CHECK(read_wrapped == wrapped);

            SecureKey wrong;
            CHECK(unlock_vault_key(kOtherPassword, read_params, read_wrapped, wrong).code() ==
                  ErrorCode::WrongPasswordOrDamaged);

            SecureKey vault_key;
            CHECK(unlock_vault_key(kPassword, read_params, read_wrapped, vault_key).ok());

            std::vector<storage::StoredRecord> records;
            CHECK(vault_file::load_records(db, vault_key, records).ok());
            CHECK(records.size() == 2);
            bool found_credential = false;
            bool found_category = false;
            for (const storage::StoredRecord& stored : records) {
                if (stored.id == credential_id) {
                    const auto decoded = record::decode_credential(stored.body);
                    found_credential = decoded && decoded->entry.title == entry.title &&
                                       decoded->entry.username == entry.username && decoded->entry.notes == entry.notes;
                } else if (stored.id == category_id) {
                    const auto decoded = record::decode_category(stored.body);
                    found_category = decoded && decoded->category.name == category.name;
                }
            }
            CHECK(found_credential);
            CHECK(found_category);

            SecretBytes secret;
            CHECK(vault_file::get_secret(db, vault_key, credential_id, secret).ok());
            std::string password;
            CHECK(record::decode_password(secret, password));
            CHECK(password == kSecretPassword);
            wipe_secret(password);
            const crypto::Status missing = vault_file::get_secret(db, vault_key, category_id, secret);
            CHECK(missing.code() == ErrorCode::Storage);
            CHECK(missing.storage_code() == static_cast<int>(storage::ErrorCode::NotFound));
            CHECK(secret.empty());

            // The wrong vault key can't read the records.
            SecureKey other;
            CHECK(SecureKey::generate(other).ok());
            CHECK(vault_file::load_records(db, other, records).code() == ErrorCode::Damaged);
            CHECK(records.empty());

            // Blobs moved between rows: the credential's details copied under the category's id,
            // and the password copied into... another credential. Both refused.
            std::vector<storage::StoredRecord> raw_records;
            CHECK(db.load_records(raw_records).ok());
            Bytes credential_blob;
            for (const storage::StoredRecord& stored : raw_records) {
                if (stored.id == credential_id) {
                    credential_blob = stored.body;
                }
            }
            CHECK(!credential_blob.empty());
            CHECK(db.put_record(category_id, credential_blob).ok());
            CHECK(vault_file::load_records(db, vault_key, records).code() == ErrorCode::Damaged);
            CHECK(records.empty());
            SecretBytes raw_secret;
            CHECK(db.get_secret(credential_id, raw_secret).ok());
            CHECK(db.put_secret(category_id, raw_secret).ok());  // the category row now "has" a password
            CHECK(vault_file::get_secret(db, vault_key, category_id, secret).code() == ErrorCode::Damaged);
            // A password blob stored as the details of its own record: refused too.
            Bytes secret_as_record(raw_secret.buffer());
            CHECK(db.put_record(category_id, secret_as_record).ok());
            CHECK(vault_file::load_records(db, vault_key, records).code() == ErrorCode::Damaged);
            // Put the category back.
            const Bytes category_body = record::encode_category(category, 0).value_or(Bytes{});
            CHECK(vault_file::put_record(db, vault_key, category_id, category_body).ok());
            CHECK(db.delete_secret(category_id).ok());
            CHECK(vault_file::load_records(db, vault_key, records).ok());

            // Changing a KDF setting in the file: unlock fails.
            storage::Header header;
            CHECK(db.read_header(header).ok());
            storage::Header tampered = header;
            tampered.kdf_ops_limit = 2;
            CHECK(db.write_header(tampered).ok());
            CHECK(vault_file::read_key_header(db, read_params, read_wrapped).ok());
            SecureKey k;
            CHECK(unlock_vault_key(kPassword, read_params, read_wrapped, k).code() ==
                  ErrorCode::WrongPasswordOrDamaged);
            // An absurd memory setting is refused before Argon2id runs.
            tampered = header;
            tampered.kdf_mem_limit = 64LL * 1024 * 1024 * 1024;
            CHECK(db.write_header(tampered).ok());
            CHECK(vault_file::read_key_header(db, read_params, read_wrapped).code() == ErrorCode::BadParameters);
            // A salt of the wrong size.
            tampered = header;
            tampered.kdf_salt = Bytes(15, 1);
            CHECK(db.write_header(tampered).ok());
            CHECK(vault_file::read_key_header(db, read_params, read_wrapped).code() == ErrorCode::BadParameters);
            CHECK(db.write_header(header).ok());  // restored

            // Change the master password: only the header changes.
            KdfParams new_params;
            Bytes new_wrapped;
            CHECK(rewrap_vault_key(vault_key, kOtherPassword, minimum_kdf_cost(), new_params, new_wrapped).ok());
            CHECK(vault_file::write_key_header(db, new_params, new_wrapped).ok());
            db.close();
        }
        {
            Database db;
            CHECK(Database::open(path, db).ok());
            KdfParams read_params;
            Bytes read_wrapped;
            CHECK(vault_file::read_key_header(db, read_params, read_wrapped).ok());
            SecureKey vault_key;
            CHECK(unlock_vault_key(kPassword, read_params, read_wrapped, vault_key).code() ==
                  ErrorCode::WrongPasswordOrDamaged);
            CHECK(unlock_vault_key(kOtherPassword, read_params, read_wrapped, vault_key).ok());
            std::vector<storage::StoredRecord> records;
            CHECK(vault_file::load_records(db, vault_key, records).ok());
            CHECK(records.size() == 2);
            SecretBytes secret;
            CHECK(vault_file::get_secret(db, vault_key, credential_id, secret).ok());
            std::string password;
            CHECK(record::decode_password(secret, password));
            CHECK(password == kSecretPassword);
            wipe_secret(password);
            db.close();
        }
        const std::vector<unsigned char> raw_after = read_file(path);
        CHECK(!contains(raw_after, entry.title));
        CHECK(!contains(raw_after, kSecretPassword));
        CHECK(!contains(raw_after, kOtherPassword));
    }

    return vault::test::result();
}
