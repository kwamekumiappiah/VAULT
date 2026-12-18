#pragma once

#include <chrono>

namespace vault::core {

// Decides when VAULT should wipe a copied password from the clipboard.
// Plain logic with no Qt: the caller passes in the current time and whether the
// clipboard still holds VAULT's copy, then carries out the returned Action.
// Passing time in (instead of reading the clock here) is what makes this testable.
class ClipboardCountdown {
public:
    using Clock = std::chrono::steady_clock;

    enum class Action {
        None,    // nothing to do
        Wipe,    // clear the clipboard now (it still holds VAULT's sensitive copy)
        Cancel,  // stop the countdown; there is nothing of VAULT's left to wipe
    };

    explicit ClipboardCountdown(std::chrono::milliseconds delay);

    // A new clear time (Settings). It applies from the next copy; a countdown already running
    // keeps its deadline.
    void set_delay(std::chrono::milliseconds delay) { delay_ = delay; }

    // A copy was made. Sensitive starts (or restarts) the countdown; non-sensitive
    // replaces any pending password, so it returns Cancel if one was pending.
    [[nodiscard]] Action on_copy(bool sensitive, Clock::time_point now);

    // Called regularly while pending. Wipe once the deadline has passed.
    [[nodiscard]] Action on_tick(Clock::time_point now, bool still_ours);

    // The clipboard changed. Cancel if someone else replaced VAULT's copy.
    [[nodiscard]] Action on_clipboard_changed(bool still_ours);

    // VAULT is locking or quitting: wipe now if VAULT's copy is still there.
    [[nodiscard]] Action on_lock_or_quit(bool still_ours);

    bool pending() const { return pending_; }
    std::chrono::milliseconds delay() const { return delay_; }

    std::chrono::milliseconds remaining(Clock::time_point now) const;  // 0 when not pending
    int seconds_left(Clock::time_point now) const;                     // rounded up, for text
    double fraction_left(Clock::time_point now) const;                 // 1.0 .. 0.0, for the bar

private:
    std::chrono::milliseconds delay_;
    Clock::time_point deadline_{};
    bool pending_ = false;
};

}  // namespace vault::core
