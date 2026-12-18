#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "core/crypto.h"
#include "core/entry.h"
#include "core/password_generator.h"

namespace vault::core {

// --- Vault health (R4) ---
//
// To find weak and reused passwords, each password is decrypted once, checked, and wiped at once.
// What is kept is only a PasswordCheck: the strength level and a fingerprint.
//
// A fingerprint is a keyed BLAKE2b hash (libsodium crypto_generichash) of the password. Equal
// passwords give equal fingerprints, so reuse shows without keeping any password. The key is
// random, made at each unlock (SecureKey::generate) and wiped on lock, so a fingerprint can't be
// matched against guesses by anyone without that key, and is meaningless after a lock.

using Fingerprint = std::array<unsigned char, 32>;

// The fingerprint of `password` under `key`. Empty only if `key` is empty or libsodium fails.
[[nodiscard]] std::optional<Fingerprint> password_fingerprint(const crypto::SecureKey& key, std::string_view password);

struct PasswordCheck {
    Strength strength = Strength::Weak;
    Fingerprint fingerprint{};
};

// Older than this, a password counts as old (365 days).
inline constexpr std::int64_t kOldPasswordSeconds = 365LL * 24 * 60 * 60;

// When the password was last set: password_changed_at, or created_at for credentials saved
// before VAULT kept that date.
[[nodiscard]] std::int64_t password_date(const Entry& entry);

struct AuditReport {
    std::vector<std::int64_t> weak;                 // Weak or Fair, in the entries' order
    std::vector<std::vector<std::int64_t>> reused;  // groups sharing a password: biggest first
    std::vector<std::int64_t> old;                  // not changed for kOldPasswordSeconds, oldest first
    std::vector<std::int64_t> no_password;          // in the entries' order
    int with_password = 0;  // credentials that have a password
    int checked = 0;        // of those, how many have a PasswordCheck yet
    int healthy = 0;        // checked, Good or better, and not reused
    // healthy / checked as a whole percentage (rounded down, so 100 means every one is fine).
    // Empty while nothing is checked.
    std::optional<int> score;

    // How many credentials have at least one of the problems above.
    [[nodiscard]] int issues() const;
};

// Looks at every entry: `checks` holds what is known about each password, by credential id
// (ones not checked yet are simply not counted in the score). `now`: Unix time, for "old".
[[nodiscard]] AuditReport audit_vault(const std::vector<Entry>& entries,
                                      const std::unordered_map<std::int64_t, PasswordCheck>& checks,
                                      std::int64_t now);

}  // namespace vault::core
