#include "core/preferences.h"

#include "core/text_rules.h"

namespace vault::core {

namespace {

const char* theme_word(ThemeChoice choice) {
    switch (choice) {
        case ThemeChoice::Light: return "light";
        case ThemeChoice::System: return "system";
        case ThemeChoice::Dark: break;
    }
    return "dark";
}

const char* motion_word(MotionChoice choice) {
    switch (choice) {
        case MotionChoice::On: return "on";
        case MotionChoice::Off: return "off";
        case MotionChoice::System: break;
    }
    return "system";
}

const char* yes_no(bool on) { return on ? "yes" : "no"; }

// "yes"/"no" (also on/off, true/false, 1/0); anything else keeps `current`.
bool read_yes_no(const std::string& value, bool current) {
    if (value == "yes" || value == "on" || value == "true" || value == "1") {
        return true;
    }
    if (value == "no" || value == "off" || value == "false" || value == "0") {
        return false;
    }
    return current;
}

}  // namespace

std::string format_preferences(const Preferences& preferences) {
    return std::string("theme=") + theme_word(preferences.theme) + "\nanimations=" + motion_word(preferences.motion) +
           "\nstart_minimized=" + yes_no(preferences.start_minimized) +
           "\nclose_to_tray=" + yes_no(preferences.close_to_tray) +
           "\nnotifications=" + yes_no(preferences.notifications) +
           "\nlanguage=" + (is_language(preferences.language) ? preferences.language : std::string("system")) + "\n";
}

Preferences parse_preferences(std::string_view text) {
    Preferences result;
    std::size_t at = 0;
    while (at <= text.size()) {
        std::size_t end = text.find('\n', at);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        std::string_view raw = text.substr(at, end - at);
        if (!raw.empty() && raw.back() == '\r') {
            raw.remove_suffix(1);  // a Windows line end (e.g. the file saved in Notepad)
        }
        const std::string line = trim(std::string(raw));
        at = end + 1;
        const std::size_t equals = line.find('=');
        if (equals == std::string::npos) {
            continue;
        }
        const std::string name = ascii_lower(trim(line.substr(0, equals)));
        const std::string value = ascii_lower(trim(line.substr(equals + 1)));
        if (name == "theme") {
            if (value == "dark") {
                result.theme = ThemeChoice::Dark;
            } else if (value == "light") {
                result.theme = ThemeChoice::Light;
            } else if (value == "system") {
                result.theme = ThemeChoice::System;
            }
        } else if (name == "animations") {
            if (value == "system") {
                result.motion = MotionChoice::System;
            } else if (value == "on") {
                result.motion = MotionChoice::On;
            } else if (value == "off") {
                result.motion = MotionChoice::Off;
            }
        } else if (name == "start_minimized") {
            result.start_minimized = read_yes_no(value, result.start_minimized);
        } else if (name == "close_to_tray") {
            result.close_to_tray = read_yes_no(value, result.close_to_tray);
        } else if (name == "notifications") {
            result.notifications = read_yes_no(value, result.notifications);
        } else if (name == "language") {
            if (value == "system" || is_language(value)) {
                result.language = value;
            }
        }
    }
    return result;
}

bool is_language(const std::string& code) {
    for (const char* known : kLanguages) {
        if (code == known) {
            return true;
        }
    }
    return false;
}

std::string pick_language(const std::string& choice, const std::vector<std::string>& windows) {
    if (is_language(choice)) {
        return choice;
    }
    for (const std::string& tag : windows) {
        const std::string main = ascii_lower(tag.substr(0, tag.find_first_of("-_")));
        if (is_language(main)) {
            return main;
        }
    }
    return "en";
}

bool use_light_theme(ThemeChoice choice, bool windows_is_light) {
    return choice == ThemeChoice::Light || (choice == ThemeChoice::System && windows_is_light);
}

bool use_animations(MotionChoice choice, bool windows_animates) {
    return choice == MotionChoice::On || (choice == MotionChoice::System && windows_animates);
}

bool backup_reminder_due(std::int64_t last_backup_at, std::int64_t now, bool has_items) {
    if (!has_items) {
        return false;
    }
    if (last_backup_at <= 0) {
        return true;
    }
    return now - last_backup_at > kBackupReminderDays * 24 * 60 * 60;
}

}  // namespace vault::core
