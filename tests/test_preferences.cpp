// How VAULT looks (M17): core::Preferences, kept in a small text file outside the vault.
#include <cstdint>
#include <string>

#include "check.h"
#include "core/preferences.h"

using namespace vault::core;

int main() {
    // Defaults: dark, animations as Windows has them.
    const Preferences none = parse_preferences("");
    CHECK(none.theme == ThemeChoice::Dark && none.motion == MotionChoice::System);
    CHECK(!none.start_minimized && !none.close_to_tray && none.notifications);

    // Round trip of every choice.
    for (const ThemeChoice theme : {ThemeChoice::Dark, ThemeChoice::Light, ThemeChoice::System}) {
        for (const MotionChoice motion : {MotionChoice::System, MotionChoice::On, MotionChoice::Off}) {
            const Preferences back = parse_preferences(format_preferences(Preferences{theme, motion}));
            CHECK(back.theme == theme && back.motion == motion);
            CHECK(!back.start_minimized && !back.close_to_tray && back.notifications);
        }
    }
    CHECK(format_preferences(Preferences{ThemeChoice::Light, MotionChoice::Off}) ==
          "theme=light\nanimations=off\nstart_minimized=no\nclose_to_tray=no\nnotifications=yes\n");

    // The tray choices: each one round-trips, and the other words for yes and no are read too.
    Preferences tray;
    tray.start_minimized = true;
    tray.close_to_tray = true;
    tray.notifications = false;
    const Preferences trayBack = parse_preferences(format_preferences(tray));
    CHECK(trayBack.start_minimized && trayBack.close_to_tray && !trayBack.notifications);
    const Preferences words = parse_preferences("start_minimized=ON\nclose_to_tray=1\nnotifications=false\n");
    CHECK(words.start_minimized && words.close_to_tray && !words.notifications);
    CHECK(parse_preferences("notifications=maybe").notifications);  // unknown: the default stays

    // Windows line ends, spaces, upper case, unknown lines and values: read kindly.
    const Preferences messy = parse_preferences("# VAULT\r\n Theme = LIGHT \r\nanimations=sometimes\r\ncolour=red\r\n");
    CHECK(messy.theme == ThemeChoice::Light && messy.motion == MotionChoice::System);
    CHECK(parse_preferences("theme=purple\nanimations=off").theme == ThemeChoice::Dark);
    CHECK(parse_preferences("theme=purple\nanimations=off").motion == MotionChoice::Off);

    // What is shown.
    CHECK(!use_light_theme(ThemeChoice::Dark, true) && use_light_theme(ThemeChoice::Light, false));
    CHECK(use_light_theme(ThemeChoice::System, true) && !use_light_theme(ThemeChoice::System, false));
    CHECK(use_animations(MotionChoice::On, false) && !use_animations(MotionChoice::Off, true));
    CHECK(use_animations(MotionChoice::System, true) && !use_animations(MotionChoice::System, false));

    // The backup reminder: only with something to lose, never backed up or over 30 days ago.
    const std::int64_t now = 1'800'000'000;
    const std::int64_t day = 24 * 60 * 60;
    CHECK(!backup_reminder_due(0, now, false));
    CHECK(backup_reminder_due(0, now, true));
    CHECK(!backup_reminder_due(now - 30 * day, now, true));
    CHECK(backup_reminder_due(now - 30 * day - 1, now, true));
    CHECK(!backup_reminder_due(now - 2 * day, now, true));
    return vault::test::result();
}
