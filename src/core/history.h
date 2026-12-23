#pragma once

// A credential's activity (D1): what happened to it and when, for the detail card's Activity tab.
// Kept encrypted in the vault like everything else (record_format.h, Kind::History): plain times
// would show when each account is used. Only the fact and the time are kept, plus which fields
// an edit changed: never a value, never a password.
//
// Also the rules for the previous passwords VAULT keeps (Kind::OldPassword, each an encrypted
// password of its own), so a password change that went wrong can be undone.

#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/entry.h"

namespace vault::core::history {

enum class EventKind : std::uint8_t {
    Edited = 1,           // details changed: `fields` says which
    PasswordAdded = 2,    // it had none before
    PasswordChanged = 3,
    PasswordRemoved = 4,
    Moved = 5,            // to another category (or to none)
    Favourited = 6,
    Unfavourited = 7,
    CopiedUsername = 8,
    CopiedPassword = 9,
    Revealed = 10,        // the password was shown
    OpenedWebsite = 11,
};
inline constexpr std::uint8_t kLastKind = 11;
[[nodiscard]] bool is_known_kind(std::uint8_t value);
// A use (copy, reveal, open), not a change.
[[nodiscard]] bool is_use(EventKind kind);

// Which fields an edit changed (Event::fields), as bits.
enum Field : std::uint32_t {
    kTitle = 1u << 0,
    kSubtitle = 1u << 1,
    kUsername = 1u << 2,
    kWebsite = 1u << 3,
    kNotes = 1u << 4,
    kTags = 1u << 5,
};
inline constexpr std::uint32_t kAllFields = (1u << 6) - 1;

struct Event {
    std::int64_t at = 0;  // Unix seconds
    EventKind kind = EventKind::Edited;
    std::uint32_t fields = 0;  // Edited only; 0 otherwise
    bool operator==(const Event& other) const {
        return at == other.at && kind == other.kind && fields == other.fields;
    }
};

// At most this many events per credential: the oldest go first.
inline constexpr std::size_t kMaxEvents = 50;
// The same use again within this time (copying a password twice in a row): one event, at the
// newer time, so the list shows what happened, not every click.
inline constexpr std::int64_t kRepeatSeconds = 60;
// Previous passwords kept per credential (when Settings keeps them): the newest few.
inline constexpr std::size_t kMaxOldPasswords = 5;

// What a save changed. `password`: whether the save set, removed or kept the password.
enum class PasswordChange { Kept, Set, Removed };
// The events for saving `after` over `before` (an existing credential), in the order they are
// added. Nothing for a new credential: its creation is shown from Entry::created_at.
// Changes to the order, the last-used time or other bookkeeping are not events.
[[nodiscard]] std::vector<Event> events_for_save(const Entry& before, const Entry& after, PasswordChange password,
                                                 std::int64_t now);

// Adds `added` (oldest first) to `log` (newest first): a use repeated within kRepeatSeconds of
// the newest event of the same kind just moves that event's time; the log keeps at most
// kMaxEvents.
void add(std::vector<Event>& log, const std::vector<Event>& added);

}  // namespace vault::core::history
