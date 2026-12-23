// A credential's activity (D1): core/history.h.
#include <vector>

#include "check.h"
#include "core/history.h"

using namespace vault::core;
using namespace vault::core::history;

namespace {

Entry sample() {
    Entry e;
    e.id = 7;
    e.title = "Demo Mail";
    e.subtitle = "Synthetic service";
    e.username = "demo_user";
    e.url = "https://mail.example.com";
    e.notes = "synthetic notes";
    e.tags = {"Demo"};
    e.has_password = true;
    return e;
}

}  // namespace

int main() {
    const std::int64_t now = 1'800'000'000;

    // Nothing changed (or only bookkeeping): no events.
    Entry same = sample();
    same.last_used_at = now;
    same.updated_at = now;
    CHECK(events_for_save(sample(), same, PasswordChange::Kept, now).empty());

    // Field edits: one Edited event naming the fields, never their values.
    Entry edited = sample();
    edited.title = "Demo Mail (work)";
    edited.notes = "other synthetic notes";
    const std::vector<Event> fields = events_for_save(sample(), edited, PasswordChange::Kept, now);
    CHECK(fields.size() == 1 && fields[0].kind == EventKind::Edited && fields[0].fields == (kTitle | kNotes));
    CHECK(fields[0].at == now);

    // Password: changed, added (had none) and removed; removing none is nothing.
    CHECK(events_for_save(sample(), sample(), PasswordChange::Set, now)[0].kind == EventKind::PasswordChanged);
    Entry without = sample();
    without.has_password = false;
    CHECK(events_for_save(without, sample(), PasswordChange::Set, now)[0].kind == EventKind::PasswordAdded);
    CHECK(events_for_save(sample(), without, PasswordChange::Removed, now)[0].kind == EventKind::PasswordRemoved);
    CHECK(events_for_save(without, without, PasswordChange::Removed, now).empty());

    // Moved and favourites.
    Entry moved = sample();
    moved.category_id = 3;
    moved.favorite = true;
    const std::vector<Event> both = events_for_save(sample(), moved, PasswordChange::Kept, now);
    CHECK(both.size() == 2 && both[0].kind == EventKind::Moved && both[1].kind == EventKind::Favourited);
    CHECK(events_for_save(moved, sample(), PasswordChange::Kept, now)[1].kind == EventKind::Unfavourited);

    // add(): newest first; the same use within a minute is one event; at most kMaxEvents.
    std::vector<Event> log;
    add(log, {Event{now, EventKind::CopiedPassword, 0}});
    add(log, {Event{now + 30, EventKind::CopiedPassword, 0}});
    CHECK(log.size() == 1 && log[0].at == now + 30);
    add(log, {Event{now + 200, EventKind::CopiedPassword, 0}});  // later: a new one
    CHECK(log.size() == 2 && log[0].at == now + 200);
    add(log, {Event{now + 210, EventKind::Edited, kTitle}, Event{now + 210, EventKind::Edited, kTitle}});
    CHECK(log.size() == 4 && log[0].kind == EventKind::Edited);  // edits are never merged
    for (int i = 0; i < 100; ++i) {
        add(log, {Event{now + 1000 + i * 100, EventKind::Revealed, 0}});
    }
    CHECK(log.size() == kMaxEvents && log[0].at == now + 1000 + 99 * 100);

    CHECK(is_use(EventKind::OpenedWebsite) && !is_use(EventKind::Moved));
    CHECK(is_known_kind(1) && is_known_kind(kLastKind) && !is_known_kind(0) && !is_known_kind(kLastKind + 1));
    return vault::test::result();
}
