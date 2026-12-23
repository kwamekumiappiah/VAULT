// Settings and auto-lock (M12).
#include <chrono>
#include <string>

#include "check.h"
#include "core/auto_lock.h"
#include "core/settings.h"

using namespace std::chrono_literals;
using vault::core::AutoLock;
using vault::core::sanitized;
using vault::core::Settings;

int main() {
    // --- Settings: defaults and out-of-range values ---
    {
        const Settings defaults = sanitized(Settings{});
        CHECK(defaults.auto_lock_minutes == 10);
        CHECK(defaults.lock_warning_seconds == 15);
        CHECK(defaults.clipboard_seconds == 20);
        CHECK(defaults.lock_with_windows);
        CHECK(defaults.lock_from_unlock);  // counts from unlocking unless changed
        CHECK(!defaults.default_category.has_value());
        CHECK(defaults.reveal_hide_seconds == 30);
        CHECK(!defaults.lock_on_minimize);
        CHECK(defaults.remember_searches);
        CHECK(defaults.recent_generations);
        CHECK(defaults.recent_minutes == 5);
        CHECK(defaults.generator_preset == "Strong");
        CHECK(defaults.password_length == 20);
        CHECK(defaults.passphrase_words == 5);
        CHECK(defaults.show_tooltips);  // explanations on until switched off
        CHECK(defaults.show_website_icons);  // W2: on; the letter tile stays where no icon is found

        Settings privacy;
        privacy.reveal_hide_seconds = 0;  // never stays never
        privacy.recent_minutes = 9;       // -> 5
        privacy.password_length = 4;      // -> 12
        privacy.passphrase_words = 50;    // -> 10
        privacy.generator_preset = "";    // -> Strong
        const Settings tidy = sanitized(privacy);
        CHECK(tidy.reveal_hide_seconds == 0);
        CHECK(tidy.recent_minutes == 5);
        CHECK(tidy.password_length == 12);
        CHECK(tidy.passphrase_words == 10);
        CHECK(tidy.generator_preset == "Strong");
        privacy.reveal_hide_seconds = 45;  // -> 30 (first of the closest)
        privacy.generator_preset = "My bank";
        CHECK(sanitized(privacy).reveal_hide_seconds == 30);
        CHECK(sanitized(privacy).generator_preset == "My bank");
        privacy.generator_preset = std::string(65, 'x');  // too long for a preset name
        CHECK(sanitized(privacy).generator_preset == "Strong");

        Settings odd;
        odd.auto_lock_minutes = 7;   // -> 5 (closest)
        odd.lock_warning_seconds = 25;  // -> 30
        odd.clipboard_seconds = 45;  // -> 30 (first of the closest)
        const Settings fixed = sanitized(odd);
        CHECK(fixed.auto_lock_minutes == 5);
        CHECK(fixed.lock_warning_seconds == 30);
        CHECK(fixed.clipboard_seconds == 30);

        Settings never;
        never.auto_lock_minutes = 0;  // never stays never
        CHECK(sanitized(never).auto_lock_minutes == 0);
        Settings huge;
        huge.auto_lock_minutes = 999;
        huge.clipboard_seconds = -5;
        CHECK(sanitized(huge).auto_lock_minutes == 30);
        CHECK(sanitized(huge).clipboard_seconds == 10);
    }

    // --- AutoLock: counts, warns, locks; use starts it again ---
    {
        const AutoLock::Clock::time_point t0{};
        AutoLock lock(5min, 15s, t0);
        CHECK(lock.enabled());
        CHECK(lock.state(t0) == AutoLock::State::Counting);
        CHECK(lock.seconds_left(t0) == 300);
        CHECK(lock.fraction_left(t0) == 1.0);
        CHECK(lock.state(t0 + 284s) == AutoLock::State::Counting);
        CHECK(lock.state(t0 + 285s) == AutoLock::State::Warning);  // 15 s left
        CHECK(lock.seconds_left(t0 + 290s) == 10);
        CHECK(lock.state(t0 + 300s) == AutoLock::State::Lock);    // exactly at the limit
        CHECK(lock.remaining(t0 + 400s).count() == 0);

        lock.activity(t0 + 290s);  // used during the warning: back to the full time
        CHECK(lock.state(t0 + 300s) == AutoLock::State::Counting);
        CHECK(lock.seconds_left(t0 + 300s) == 290);
        CHECK(lock.state(t0 + 590s) == AutoLock::State::Lock);

        lock.activity(t0 + 100s);  // an earlier time changes nothing
        CHECK(lock.state(t0 + 590s) == AutoLock::State::Lock);

        CHECK(lock.seconds_left(t0 + 589s + 1ms) == 1);  // rounded up (deadline 590 s after the last use)
        CHECK(lock.fraction_left(t0 + 440s) == 0.5);
    }
    {
        const AutoLock::Clock::time_point t0{};
        AutoLock off(0s, 15s, t0);  // never
        CHECK(!off.enabled());
        CHECK(off.state(t0 + 1000h) == AutoLock::State::Off);
        CHECK(off.fraction_left(t0) == 0.0);

        AutoLock quiet(1min, 0s, t0);  // no warning
        CHECK(quiet.state(t0 + 59s) == AutoLock::State::Counting);
        CHECK(quiet.state(t0 + 60s) == AutoLock::State::Lock);

        AutoLock changed(5min, 15s, t0);
        changed.set_times(1min, 10s, t0 + 200s);  // a new setting starts from the full new time
        CHECK(changed.seconds_left(t0 + 200s) == 60);
        CHECK(changed.state(t0 + 250s) == AutoLock::State::Warning);
        changed.set_times(0s, 10s, t0 + 250s);
        CHECK(changed.state(t0 + 250s) == AutoLock::State::Off);

        AutoLock odd(10s, 30s, t0);  // a warning longer than the time: the whole time is the warning
        CHECK(odd.state(t0) == AutoLock::State::Warning);

        // Counting from unlock: use doesn't restart it; restart() (Stay unlocked) does.
        AutoLock session(5min, 15s, t0);
        session.set_count_from_unlock(true);
        CHECK(session.counts_from_unlock());
        session.activity(t0 + 200s);
        CHECK(session.seconds_left(t0 + 200s) == 100);
        CHECK(session.state(t0 + 300s) == AutoLock::State::Lock);
        session.restart(t0 + 290s);
        CHECK(session.seconds_left(t0 + 290s) == 300);
        session.set_count_from_unlock(false);
        session.activity(t0 + 400s);  // back to last use: activity counts again
        CHECK(session.seconds_left(t0 + 400s) == 300);
    }

    return vault::test::result();
}
