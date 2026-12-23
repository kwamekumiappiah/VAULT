#include "core/history.h"

namespace vault::core::history {

bool is_known_kind(std::uint8_t value) { return value >= 1 && value <= kLastKind; }

bool is_use(EventKind kind) {
    switch (kind) {
        case EventKind::CopiedUsername:
        case EventKind::CopiedPassword:
        case EventKind::Revealed:
        case EventKind::OpenedWebsite:
            return true;
        default:
            return false;
    }
}

std::vector<Event> events_for_save(const Entry& before, const Entry& after, PasswordChange password,
                                   std::int64_t now) {
    std::vector<Event> events;
    std::uint32_t fields = 0;
    fields |= before.title != after.title ? kTitle : 0u;
    fields |= before.subtitle != after.subtitle ? kSubtitle : 0u;
    fields |= before.username != after.username ? kUsername : 0u;
    fields |= before.url != after.url ? kWebsite : 0u;
    fields |= before.notes != after.notes ? kNotes : 0u;
    fields |= before.tags != after.tags ? kTags : 0u;
    if (fields != 0) {
        events.push_back(Event{now, EventKind::Edited, fields});
    }
    if (password == PasswordChange::Set) {
        events.push_back(Event{now, before.has_password ? EventKind::PasswordChanged : EventKind::PasswordAdded, 0});
    } else if (password == PasswordChange::Removed && before.has_password) {
        events.push_back(Event{now, EventKind::PasswordRemoved, 0});
    }
    if (before.category_id != after.category_id) {
        events.push_back(Event{now, EventKind::Moved, 0});
    }
    if (before.favorite != after.favorite) {
        events.push_back(Event{now, after.favorite ? EventKind::Favourited : EventKind::Unfavourited, 0});
    }
    return events;
}

void add(std::vector<Event>& log, const std::vector<Event>& added) {
    for (const Event& event : added) {
        if (is_use(event.kind) && !log.empty()) {
            Event& newest = log.front();
            if (newest.kind == event.kind && event.at >= newest.at && event.at - newest.at < kRepeatSeconds) {
                newest.at = event.at;  // the same use again, straight after: one event
                continue;
            }
        }
        log.insert(log.begin(), event);
    }
    if (log.size() > kMaxEvents) {
        log.resize(kMaxEvents);
    }
}

}  // namespace vault::core::history
