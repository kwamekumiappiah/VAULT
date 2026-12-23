#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <optional>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "core/crypto.h"
#include "core/entry.h"
#include "core/password_generator.h"
#include "core/search.h"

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

// "Old" (kOldPasswordSeconds, password_date, password_is_old) is in core/entry.h: the search's
// is:old uses the same rule.

struct AuditReport {
    std::vector<std::int64_t> weak;                 // Strength::Weak, in the entries' order
    std::vector<std::int64_t> fair;                 // Strength::Fair, in the entries' order (R5)
    std::vector<std::vector<std::int64_t>> reused;  // groups sharing a password: biggest first
    std::vector<std::int64_t> old;                  // not changed for kOldPasswordSeconds, oldest first
    std::vector<std::int64_t> no_password;          // in the entries' order
    std::vector<std::int64_t> no_website;           // no website (url), in the entries' order (R5)
    // R5: has a password that could not be decrypted (damaged), in the entries' order. Not
    // checked, so not in the score.
    std::vector<std::int64_t> unreadable;
    int total = 0;          // every credential
    int with_password = 0;  // credentials that have a password
    int checked = 0;        // of those, how many have a PasswordCheck yet
    int healthy = 0;        // checked, Good or better, and not reused
    // healthy / checked as a whole percentage (rounded down, so 100 means every one is fine).
    // Empty while nothing is checked.
    std::optional<int> score;

    // How many credentials have at least one of these problems: weak, fair, reused, old, no
    // password. (A missing website is a recommendation, not a risk.)
    [[nodiscard]] int issues() const;
    // How many credentials share their password with another (all the reused groups together).
    [[nodiscard]] int reused_count() const;
    // True while some passwords are neither checked nor unreadable yet.
    [[nodiscard]] bool checking() const;
};

// Looks at every entry: `checks` holds what is known about each password, by credential id
// (ones not checked yet are simply not counted in the score). `now`: Unix time, for "old".
// `unreadable`: credentials whose password could not be decrypted (they count as unreadable even
// if `checks` has them).
[[nodiscard]] AuditReport audit_vault(const std::vector<Entry>& entries,
                                      const std::unordered_map<std::int64_t, PasswordCheck>& checks,
                                      std::int64_t now, const std::unordered_set<std::int64_t>& unreadable = {});

// --- The Security Center (R5) ---

// The Vault Health word for a score: Excellent 90 and up, Good 75 to 89, Fair 50 to 74,
// At risk below 50.
enum class HealthLevel { Excellent, Good, Fair, AtRisk };
[[nodiscard]] HealthLevel health_level(int score);

// The Password Security Overview chart: every credential counted exactly once, in this order
// of precedence: no password, unreadable, not checked yet, reused (whatever its strength),
// then by strength. The parts add up to the number of credentials.
struct PasswordBuckets {
    int strong = 0;       // Good or better, not reused (the score's "healthy")
    int fair = 0;         // Fair, not reused
    int weak = 0;         // Weak, not reused
    int reused = 0;       // shares its password with another credential
    int no_password = 0;
    int unreadable = 0;   // could not be decrypted
    int unchecked = 0;    // has a password that is not checked yet (while the check runs)

    [[nodiscard]] int total() const;
};
[[nodiscard]] PasswordBuckets password_buckets(const AuditReport& report);

// `part` of `total` in tenths of a percent, rounded half up (24 of 28 -> 857, shown "85.7%").
// 0 when `total` is 0.
[[nodiscard]] int percent_tenths(int part, int total);

// The Security Recommendations, most important first.
enum class Recommendation {
    UpdateReused,    // passwords used for more than one credential
    StrengthenWeak,  // Strength::Weak
    ImproveFair,     // Strength::Fair
    ChangeOld,       // not changed for a year
    AddPasswords,    // credentials without a password
    AddWebsites,     // credentials without a website
};
struct RecommendationItem {
    Recommendation kind = Recommendation::UpdateReused;
    int count = 0;  // how many credentials it is about (the list its Review shows)
};
// The ones that apply (count above 0), most important first.
[[nodiscard]] std::vector<RecommendationItem> recommendations(const AuditReport& report);
// The search that lists exactly the credentials a recommendation is about: "is:reused",
// "is:weak", "is:fair", "is:old", "no:password" or "no:website".
[[nodiscard]] const char* review_filter(Recommendation kind);

// The Security Checks card: how each check stands.
enum class CheckState {
    Pass,     // fine
    Warn,     // could be better
    Fail,     // something is wrong
    Pending,  // not known (yet)
};
struct SecurityChecks {
    CheckState master = CheckState::Pending;      // Pass: Strong or better; Warn: weaker; Pending: not known
    CheckState encryption = CheckState::Pass;     // every record is encrypted (XChaCha20-Poly1305)
    CheckState auto_lock = CheckState::Pass;      // Warn: off
    CheckState uniqueness = CheckState::Pending;  // Pass: no reuse; Warn: reuse; Pending: still checking
    CheckState integrity = CheckState::Pass;      // Fail: a password could not be decrypted
    CheckState recovery = CheckState::Warn;       // Pass: a recovery key is set up (R6); Warn: none
};
// `master`: the master password's strength, measured at unlock (empty when not known).
// `auto_lock_minutes`: 0 when auto-lock is off.
// `has_recovery_key`: whether the vault has a recovery key (VaultSession::has_recovery_key).
[[nodiscard]] SecurityChecks security_checks(const AuditReport& report, std::optional<Strength> master,
                                             int auto_lock_minutes, bool has_recovery_key = false);

// B1: Pass if the last backup (Unix seconds, 0 = never) is less than kBackupDueDays old;
// Warn otherwise (none yet, or an old one).
inline constexpr int kBackupDueDays = 30;
[[nodiscard]] CheckState backup_check(std::int64_t last_backup_at, std::int64_t now);

// The score Vault Health and the Security Center show: the passwords' score, but 100 only when
// nothing needs a look. Any credential with an issue, or any check that warns or fails (master
// password, auto-lock, reuse, data integrity, recovery key, `backup`), keeps it at 99 at most.
// Empty while nothing is checked (like AuditReport::score).
[[nodiscard]] std::optional<int> overall_score(const AuditReport& report, const SecurityChecks& checks,
                                               CheckState backup);

// --- One credential's Security tab (D1) ---

// How its website address is reached.
enum class SiteSafety {
    None,       // no website
    Secure,     // https://
    NotSecure,  // http://: what is typed there can be read on the way
    Unknown,    // something else (no scheme, another kind of address)
};
[[nodiscard]] SiteSafety site_safety(const std::string& url);

struct CredentialSecurity {
    bool has_password = false;
    bool unreadable = false;  // its password could not be decrypted
    bool checked = false;     // its strength is known (has a PasswordCheck)
    Strength strength = Strength::Weak;
    std::vector<std::int64_t> reused_with;  // the other credentials with the same password, in the entries' order
    bool old = false;                       // password_is_old
    std::int64_t password_set_at = 0;       // password_date
    SiteSafety site = SiteSafety::None;

    // Nothing to do: a checked, strong-enough (Good or better), unique, recent password, and a
    // secure or no website.
    [[nodiscard]] bool fine() const;
};
// What VAULT knows about `entry`'s password and website, from the vault's audit (`report`) and
// the checks behind it.
[[nodiscard]] CredentialSecurity credential_security(const Entry& entry, const AuditReport& report,
                                                     const std::unordered_map<std::int64_t, PasswordCheck>& checks,
                                                     std::int64_t now);

// The ids for is:weak, is:fair and is:reused (see core/search.h).
[[nodiscard]] PasswordFlags password_flags(const AuditReport& report);

}  // namespace vault::core
