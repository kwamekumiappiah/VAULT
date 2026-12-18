#pragma once

#include <chrono>

namespace vault::core {

// Decides when VAULT locks itself after a time without use (M12). Plain logic with no Qt: the
// caller says when the user did something and asks what to do now, passing the time in (like
// ClipboardCountdown), which is what makes it testable.
class AutoLock {
public:
    using Clock = std::chrono::steady_clock;

    enum class State {
        Off,      // auto-lock is set to never
        Counting, // time is running, no warning yet
        Warning,  // the last seconds: show "Locking in 0:10..." with Stay unlocked
        Lock,     // the time is up: lock now
    };

    // `idle`: time without use before locking (0 = never); `warning`: how long before the end
    // the warning shows (0 = none).
    AutoLock(std::chrono::seconds idle, std::chrono::seconds warning, Clock::time_point now);

    void set_times(std::chrono::seconds idle, std::chrono::seconds warning, Clock::time_point now);
    void activity(Clock::time_point now);  // the user did something: start again (only when counting from last use)
    void restart(Clock::time_point now);   // start again whatever the mode (e.g. "Stay unlocked")

    // Count from unlocking: use no longer restarts the time; it runs out a fixed time after unlocking.
    void set_count_from_unlock(bool on) { from_unlock_ = on; }
    [[nodiscard]] bool counts_from_unlock() const { return from_unlock_; }

    [[nodiscard]] State state(Clock::time_point now) const;
    [[nodiscard]] std::chrono::milliseconds remaining(Clock::time_point now) const;  // 0 when Off or Lock
    [[nodiscard]] int seconds_left(Clock::time_point now) const;  // rounded up, for text
    [[nodiscard]] double fraction_left(Clock::time_point now) const;  // 1.0 .. 0.0, for the bar (0 when Off)
    [[nodiscard]] bool enabled() const { return idle_.count() > 0; }

private:
    std::chrono::seconds idle_;
    std::chrono::seconds warning_;
    Clock::time_point last_activity_;
    bool from_unlock_ = false;
};

}  // namespace vault::core
