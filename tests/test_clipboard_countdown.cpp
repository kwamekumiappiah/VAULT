#include <chrono>

#include "check.h"
#include "core/clipboard_countdown.h"

using vault::core::ClipboardCountdown;
using Action = ClipboardCountdown::Action;
using namespace std::chrono_literals;

int main() {
    // Any fixed start time works: the class only compares times we give it.
    const auto t0 = ClipboardCountdown::Clock::time_point{} + 1h;

    // Nothing pending at first; a non-sensitive copy doesn't start a countdown.
    {
        ClipboardCountdown cc(20s);
        CHECK(!cc.pending());
        CHECK(cc.on_copy(false, t0) == Action::None);
        CHECK(!cc.pending());
        CHECK(cc.remaining(t0) == 0ms);
        CHECK(cc.fraction_left(t0) == 0.0);
    }

    // A sensitive copy starts a 20 s countdown; text rounds up; wipe exactly at 20 s.
    {
        ClipboardCountdown cc(20s);
        CHECK(cc.on_copy(true, t0) == Action::None);
        CHECK(cc.pending());
        CHECK(cc.seconds_left(t0) == 20);
        CHECK(cc.fraction_left(t0) == 1.0);
        CHECK(cc.seconds_left(t0 + 800ms) == 20);              // 19.2 s left shows as 20
        CHECK(cc.seconds_left(t0 + 19'001ms) == 1);
        CHECK(cc.on_tick(t0 + 19'900ms, true) == Action::None); // not yet
        CHECK(cc.pending());
        CHECK(cc.on_tick(t0 + 20s, true) == Action::Wipe);      // deadline reached
        CHECK(!cc.pending());
        CHECK(cc.on_tick(t0 + 21s, true) == Action::None);      // only wipes once
    }

    // Copying the password again restarts the countdown from the full delay.
    {
        ClipboardCountdown cc(20s);
        CHECK(cc.on_copy(true, t0) == Action::None);
        CHECK(cc.on_copy(true, t0 + 10s) == Action::None);
        CHECK(cc.remaining(t0 + 10s) == 20s);
        CHECK(cc.on_tick(t0 + 25s, true) == Action::None);      // old deadline no longer applies
        CHECK(cc.on_tick(t0 + 30s, true) == Action::Wipe);
    }

    // Copying a username during a countdown cancels it (the password is gone).
    {
        ClipboardCountdown cc(20s);
        CHECK(cc.on_copy(true, t0) == Action::None);
        CHECK(cc.on_copy(false, t0 + 5s) == Action::Cancel);
        CHECK(!cc.pending());
    }

    // Another app replacing the clipboard cancels; VAULT never wipes someone else's data.
    {
        ClipboardCountdown cc(20s);
        CHECK(cc.on_copy(true, t0) == Action::None);
        CHECK(cc.on_clipboard_changed(true) == Action::None);   // our own change: ignore
        CHECK(cc.pending());
        CHECK(cc.on_clipboard_changed(false) == Action::Cancel);
        CHECK(!cc.pending());

        CHECK(cc.on_copy(true, t0) == Action::None);
        CHECK(cc.on_tick(t0 + 5s, false) == Action::Cancel);    // noticed on a tick instead
    }

    // Lock or quit wipes now, but only if VAULT's copy is still on the clipboard.
    {
        ClipboardCountdown cc(20s);
        CHECK(cc.on_lock_or_quit(true) == Action::None);        // nothing pending
        CHECK(cc.on_copy(true, t0) == Action::None);
        CHECK(cc.on_lock_or_quit(true) == Action::Wipe);
        CHECK(!cc.pending());

        CHECK(cc.on_copy(true, t0) == Action::None);
        CHECK(cc.on_lock_or_quit(false) == Action::Cancel);
    }

    // Remaining time never goes negative.
    {
        ClipboardCountdown cc(20s);
        CHECK(cc.on_copy(true, t0) == Action::None);
        CHECK(cc.remaining(t0 + 30s) == 0ms);
        CHECK(cc.seconds_left(t0 + 30s) == 0);
        CHECK(cc.fraction_left(t0 + 30s) == 0.0);
    }

    // A new clear time (Settings) applies from the next copy; a running countdown keeps its deadline.
    {
        const ClipboardCountdown::Clock::time_point t0{};
        ClipboardCountdown cc(20s);
        CHECK(cc.on_copy(true, t0) == Action::None);
        cc.set_delay(60s);
        CHECK(cc.delay() == 60s);
        CHECK(cc.on_tick(t0 + 20s, true) == Action::Wipe);  // the old deadline still holds
        CHECK(cc.on_copy(true, t0 + 30s) == Action::None);
        CHECK(cc.on_tick(t0 + 89s, true) == Action::None);
        CHECK(cc.on_tick(t0 + 90s, true) == Action::Wipe);  // 60 s after the new copy
    }

    return vault::test::result();
}
