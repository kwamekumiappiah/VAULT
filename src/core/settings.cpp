#include "core/settings.h"

#include <algorithm>
#include <cstdlib>
#include <utility>

#include "core/record_format.h"

namespace vault::core {

namespace {

// The allowed value closest to `value` (the first one wins a tie).
template <std::size_t N>
int nearest(int value, const std::array<int, N>& choices) {
    int best = choices[0];
    for (const int choice : choices) {
        if (std::abs(choice - value) < std::abs(best - value)) {
            best = choice;
        }
    }
    return best;
}

}  // namespace

Settings sanitized(Settings settings) {
    // Auto-lock: "never" stays never; anything else goes to the nearest real choice.
    if (settings.auto_lock_minutes != 0) {
        int best = 0;
        for (const int choice : kAutoLockChoices) {
            if (choice != 0 && (best == 0 || std::abs(choice - settings.auto_lock_minutes) <
                                                 std::abs(best - settings.auto_lock_minutes))) {
                best = choice;
            }
        }
        settings.auto_lock_minutes = best;
    }
    settings.lock_warning_seconds = nearest(settings.lock_warning_seconds, kLockWarningChoices);
    if (settings.auto_lock_minutes != 0) {
        // The warning can't start before the idle time does: keep it under the whole time.
        while (settings.lock_warning_seconds >= settings.auto_lock_minutes * 60) {
            settings.lock_warning_seconds = settings.lock_warning_seconds == 30 ? 15
                                          : settings.lock_warning_seconds == 15 ? 10 : 0;
        }
    }
    settings.clipboard_seconds = nearest(settings.clipboard_seconds, kClipboardChoices);
    if (settings.reveal_hide_seconds != 0) {  // "never" stays never
        int best = kRevealHideChoices[0];
        for (const int choice : kRevealHideChoices) {
            if (choice != 0 && std::abs(choice - settings.reveal_hide_seconds) < std::abs(best - settings.reveal_hide_seconds)) {
                best = choice;
            }
        }
        settings.reveal_hide_seconds = best;
    }
    settings.recent_minutes = nearest(settings.recent_minutes, kRecentMinutesChoices);
    settings.password_length =
        std::clamp(settings.password_length, kMinDefaultPasswordLength, kMaxDefaultPasswordLength);
    settings.passphrase_words = std::clamp(settings.passphrase_words, kMinDefaultWords, kMaxDefaultWords);
    if (settings.generator_preset.empty() || settings.generator_preset.size() > kMaxPresetNameLength) {
        settings.generator_preset = "Strong";
    }
    // Backups: only usable entries, newest first, each path once, at most kMaxBackupHistory.
    std::vector<BackupRecord> kept;
    std::stable_sort(settings.backups.begin(), settings.backups.end(),
                     [](const BackupRecord& a, const BackupRecord& b) { return a.at > b.at; });
    for (BackupRecord& backup : settings.backups) {
        const bool usable = backup.at > 0 && !backup.path.empty() && backup.path.size() <= kMaxBackupPathBytes &&
                            backup.path.find('\0') == std::string::npos && record::is_valid_utf8(backup.path);
        const bool seen = std::any_of(kept.begin(), kept.end(),
                                      [&backup](const BackupRecord& k) { return k.path == backup.path; });
        if (usable && !seen && kept.size() < kMaxBackupHistory) {
            kept.push_back(std::move(backup));
        }
    }
    settings.backups = std::move(kept);
    return settings;}

}  // namespace vault::core
