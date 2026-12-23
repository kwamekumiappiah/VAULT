#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace vault::core {

// B1: one backup made with Backup Vault, remembered so the Backups dialog can list it.
struct BackupRecord {
    std::int64_t at = 0;  // when it was made (seconds since 1970)
    std::string path;     // where it was saved, UTF-8 (the user's own choice of folder; not secret)
};
inline constexpr std::size_t kMaxBackupHistory = 20;      // the newest ones are kept
inline constexpr std::size_t kMaxBackupPathBytes = 1024;  // a longer path isn't remembered

// VAULT's settings (M12). Kept in memory while VAULT runs; saved to disk with storage (M14).
// None of them is secret.
struct Settings {
    int auto_lock_minutes = 10;       // 0 = never
    int lock_warning_seconds = 15;    // how long before locking the warning shows (0 = no warning)
    bool lock_from_unlock = true;     // count from unlocking (a fixed session) instead of from the last use
    bool lock_with_windows = true;    // lock when Windows locks, switches user or the PC sleeps
    int clipboard_seconds = 20;       // a copied password is wiped from the clipboard after this
    std::optional<std::int64_t> default_category;  // new credentials start here (empty = Uncategorized)

    // Privacy
    int reveal_hide_seconds = 30;    // a shown password goes back to dots after this (0 = never)
    bool lock_on_minimize = false;   // lock when VAULT is minimized
    bool remember_searches = true;   // keep recent searches (in memory, cleared on lock)
    bool recent_generations = true;  // keep Recent Generations on the generator page
    int recent_minutes = 5;          // how long each one is kept

    // Password generator: what it starts with
    std::string generator_preset = "Strong";  // "Strong", "Memorable", "PIN" or a saved rule's name
    int password_length = 20;                 // Strong: characters
    int passphrase_words = 5;                 // Memorable: words

    // Appearance
    bool show_tooltips = true;  // explanations when pointing at buttons and rows (R5)

    // Website icons (W2): on by default. While off, VAULT never goes online (the saved icons are
    // kept, just not shown).
    bool show_website_icons = true;

    // Backup (B1): when the last backup was made (Unix seconds), 0 = never. Set by
    // VaultSession::make_backup, shown in Settings and the Security Center.
    std::int64_t last_backup_at = 0;
    std::vector<BackupRecord> backups;  // B1: newest first, at most kMaxBackupHistory, one per path

    // D1: keep each credential's previous passwords (the newest history::kMaxOldPasswords,
    // encrypted), shown in its Activity tab. Turning it off also deletes the ones kept.
    bool keep_password_history = true;
};

// The choices the Settings page offers.
inline constexpr std::array<int, 7> kAutoLockChoices = {1, 2, 5, 10, 15, 30, 0};  // 0 = never
inline constexpr std::array<int, 4> kLockWarningChoices = {0, 10, 15, 30};
inline constexpr std::array<int, 5> kClipboardChoices = {10, 20, 30, 60, 90};
inline constexpr std::array<int, 4> kRevealHideChoices = {10, 30, 60, 0};  // 0 = never
inline constexpr std::array<int, 3> kRecentMinutesChoices = {1, 5, 15};
inline constexpr int kMinDefaultPasswordLength = 12;  // the generator allows 8, but defaults start at 12
inline constexpr int kMaxDefaultPasswordLength = 64;
inline constexpr int kMinDefaultWords = 3;
inline constexpr int kMaxDefaultWords = 10;
inline constexpr std::size_t kMaxPresetNameLength = 64;

// The nearest allowed value for each setting (e.g. 7 minutes -> 5, 45 s -> 30 s), so settings
// read from anywhere (later: from disk) can never be out of range. A warning longer than the
// auto-lock time is shortened to fit; lengths are clamped; an empty or over-long preset name
// becomes "Strong" (a saved rule that no longer exists is the page's to handle).
[[nodiscard]] Settings sanitized(Settings settings);

}  // namespace vault::core
