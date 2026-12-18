#include "core/auto_lock.h"

#include <algorithm>

namespace vault::core {

AutoLock::AutoLock(std::chrono::seconds idle, std::chrono::seconds warning, Clock::time_point now)
    : idle_(std::max(idle, std::chrono::seconds(0))),
      warning_(std::clamp(warning, std::chrono::seconds(0), idle_)),
      last_activity_(now) {}

void AutoLock::set_times(std::chrono::seconds idle, std::chrono::seconds warning, Clock::time_point now) {
    idle_ = std::max(idle, std::chrono::seconds(0));
    warning_ = std::clamp(warning, std::chrono::seconds(0), idle_);
    last_activity_ = now;  // a new setting starts from the full time
}

void AutoLock::activity(Clock::time_point now) {
    if (!from_unlock_) {
        restart(now);
    }
}

void AutoLock::restart(Clock::time_point now) {
    last_activity_ = std::max(last_activity_, now);  // a clock that seems to go back changes nothing
}

std::chrono::milliseconds AutoLock::remaining(Clock::time_point now) const {
    if (!enabled()) {
        return std::chrono::milliseconds(0);
    }
    const auto deadline = last_activity_ + idle_;
    if (now >= deadline) {
        return std::chrono::milliseconds(0);
    }
    return std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now);
}

AutoLock::State AutoLock::state(Clock::time_point now) const {
    if (!enabled()) {
        return State::Off;
    }
    const auto left = remaining(now);
    if (left.count() == 0) {
        return State::Lock;
    }
    if (warning_.count() > 0 && left <= warning_) {
        return State::Warning;
    }
    return State::Counting;
}

int AutoLock::seconds_left(Clock::time_point now) const {
    const auto left = remaining(now).count();
    return static_cast<int>((left + 999) / 1000);
}

double AutoLock::fraction_left(Clock::time_point now) const {
    if (!enabled()) {
        return 0.0;
    }
    const double total = static_cast<double>(std::chrono::duration_cast<std::chrono::milliseconds>(idle_).count());
    return static_cast<double>(remaining(now).count()) / total;
}

}  // namespace vault::core
