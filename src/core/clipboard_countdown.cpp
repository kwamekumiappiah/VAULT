#include "core/clipboard_countdown.h"

#include <algorithm>

namespace vault::core {

using std::chrono::milliseconds;

ClipboardCountdown::ClipboardCountdown(milliseconds delay) : delay_(delay) {}

ClipboardCountdown::Action ClipboardCountdown::on_copy(bool sensitive, Clock::time_point now) {
    if (sensitive) {
        pending_ = true;
        deadline_ = now + delay_;
        return Action::None;
    }
    if (pending_) {
        pending_ = false;  // the password was just replaced on the clipboard
        return Action::Cancel;
    }
    return Action::None;
}

ClipboardCountdown::Action ClipboardCountdown::on_tick(Clock::time_point now, bool still_ours) {
    if (!pending_) {
        return Action::None;
    }
    if (!still_ours) {
        pending_ = false;
        return Action::Cancel;
    }
    if (now >= deadline_) {
        pending_ = false;
        return Action::Wipe;
    }
    return Action::None;
}

ClipboardCountdown::Action ClipboardCountdown::on_clipboard_changed(bool still_ours) {
    if (pending_ && !still_ours) {
        pending_ = false;
        return Action::Cancel;
    }
    return Action::None;
}

ClipboardCountdown::Action ClipboardCountdown::on_lock_or_quit(bool still_ours) {
    if (!pending_) {
        return Action::None;
    }
    pending_ = false;
    return still_ours ? Action::Wipe : Action::Cancel;
}

milliseconds ClipboardCountdown::remaining(Clock::time_point now) const {
    if (!pending_) {
        return milliseconds(0);
    }
    const auto left = std::chrono::duration_cast<milliseconds>(deadline_ - now);
    return std::max(left, milliseconds(0));
}

int ClipboardCountdown::seconds_left(Clock::time_point now) const {
    const auto ms = remaining(now).count();
    return static_cast<int>((ms + 999) / 1000);  // round up: 19.2 s shows as 20 s
}

double ClipboardCountdown::fraction_left(Clock::time_point now) const {
    if (!pending_ || delay_.count() <= 0) {
        return 0.0;
    }
    return static_cast<double>(remaining(now).count()) / static_cast<double>(delay_.count());
}

}  // namespace vault::core
