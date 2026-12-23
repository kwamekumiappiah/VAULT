#pragma once

// How VAULT looks (M17): the theme and whether it animates. Unlike the settings (settings.h),
// these are kept OUTSIDE the encrypted vault, in a small text file next to it, so the Unlock
// screen already looks the chosen way. Nothing in it is secret.
//
// The file is plain lines of "name=value":
//   theme=dark          dark, light or system (follow Windows' light/dark setting)
//   animations=system   system (follow Windows' "Animation effects"), on or off
//   start_minimized=no  yes: when Windows starts VAULT (Start with Windows), it waits in the tray
//   close_to_tray=no    yes: the window's close button hides VAULT to the tray instead of quitting
//   notifications=yes   small Windows pop-ups from the tray (never a password, name or website)
// Unknown lines and values are ignored, so a damaged or older file only gives the defaults.

#include <cstdint>
#include <string>
#include <string_view>

namespace vault::core {

enum class ThemeChoice { Dark, Light, System };
enum class MotionChoice { System, On, Off };

struct Preferences {
    ThemeChoice theme = ThemeChoice::Dark;  // VAULT's own design is the dark one
    MotionChoice motion = MotionChoice::System;
    bool start_minimized = false;
    bool close_to_tray = false;
    bool notifications = true;
};

[[nodiscard]] std::string format_preferences(const Preferences& preferences);
[[nodiscard]] Preferences parse_preferences(std::string_view text);

// What to show: light colours or not, given what Windows uses now.
[[nodiscard]] bool use_light_theme(ThemeChoice choice, bool windows_is_light);
// Whether to animate, given Windows' "Animation effects" switch.
[[nodiscard]] bool use_animations(MotionChoice choice, bool windows_animates);

// Days without a backup after which VAULT reminds you (a notification at unlock).
inline constexpr std::int64_t kBackupReminderDays = 30;
// Whether to remind: there is something to lose (`has_items`) and no backup was ever made
// (`last_backup_at` 0) or the last one is over kBackupReminderDays old. Times in Unix seconds.
[[nodiscard]] bool backup_reminder_due(std::int64_t last_backup_at, std::int64_t now, bool has_items);

}  // namespace vault::core
