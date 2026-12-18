// Vault health (R4): fingerprints, weak / reused / old / no-password, and the score.
// Synthetic passwords only.
#include "check.h"
#include "core/init.h"
#include "core/vault_audit.h"

using namespace vault::core;
using vault::core::crypto::SecureKey;

namespace {

Entry make(std::int64_t id, bool has_password, std::int64_t created, std::int64_t changed = 0) {
    Entry e;
    e.id = id;
    e.title = "Synthetic " + std::to_string(id);
    e.has_password = has_password;
    e.created_at = created;
    e.password_changed_at = changed;
    return e;
}

}  // namespace

int main() {
    CHECK(initialize());

    // --- Fingerprints ---
    {
        SecureKey key;
        CHECK(SecureKey::generate(key).ok());
        const auto a = password_fingerprint(key, "Synthetic-Pw-Amber-1");
        const auto a2 = password_fingerprint(key, "Synthetic-Pw-Amber-1");
        const auto b = password_fingerprint(key, "Synthetic-Pw-Amber-2");
        CHECK(a && a2 && b);
        CHECK(*a == *a2);  // the same password, the same fingerprint
        CHECK(*a != *b);
        // Another key (another unlock): the same password gives another fingerprint.
        SecureKey other;
        CHECK(SecureKey::generate(other).ok());
        const auto c = password_fingerprint(other, "Synthetic-Pw-Amber-1");
        CHECK(c && *c != *a);
        // No key: no fingerprint.
        SecureKey none;
        CHECK(!password_fingerprint(none, "Synthetic-Pw-Amber-1"));
    }

    // --- The report ---
    {
        const std::int64_t now = 2'000'000'000;
        const std::int64_t year = kOldPasswordSeconds;
        std::vector<Entry> entries = {
            make(1, true, now - 10),                    // strong, unique
            make(2, true, now - 10),                    // weak
            make(3, true, now - 10),                    // reused with 4
            make(4, true, now - 2 * year),              // reused with 3, and old (created, no change date)
            make(5, false, now - 3 * year),             // no password: never "old"
            make(6, true, now - 3 * year, now - 10),    // created long ago, password changed lately
            make(7, true, now - 10),                    // not checked yet
        };
        PasswordCheck strong{Strength::Strong, {}};
        strong.fingerprint[0] = 1;
        PasswordCheck weak{Strength::Fair, {}};
        weak.fingerprint[0] = 2;
        PasswordCheck shared{Strength::Excellent, {}};
        shared.fingerprint[0] = 3;
        PasswordCheck good{Strength::Good, {}};
        good.fingerprint[0] = 4;
        const std::unordered_map<std::int64_t, PasswordCheck> checks = {
            {1, strong}, {2, weak}, {3, shared}, {4, shared}, {6, good}};

        const AuditReport r = audit_vault(entries, checks, now);
        CHECK((r.weak == std::vector<std::int64_t>{2}));
        CHECK(r.reused.size() == 1 && (r.reused[0] == std::vector<std::int64_t>{3, 4}));
        CHECK((r.old == std::vector<std::int64_t>{4}));
        CHECK((r.no_password == std::vector<std::int64_t>{5}));
        CHECK(r.with_password == 6);
        CHECK(r.checked == 5);
        CHECK(r.healthy == 2);           // 1 and 6
        CHECK(r.score && *r.score == 40);  // 2 of 5
        CHECK(r.issues() == 4);          // 2, 3, 4, 5 (4 counted once)

        // Old: exactly a year counts; oldest first.
        entries.push_back(make(8, true, now - year));
        const AuditReport r2 = audit_vault(entries, checks, now);
        CHECK((r2.old == std::vector<std::int64_t>{4, 8}));

        // Groups: biggest first.
        std::vector<Entry> many = {make(1, true, now), make(2, true, now), make(3, true, now),
                                   make(4, true, now), make(5, true, now)};
        PasswordCheck x{Strength::Strong, {}};
        x.fingerprint[0] = 9;
        PasswordCheck y{Strength::Strong, {}};
        y.fingerprint[0] = 8;
        const AuditReport r3 = audit_vault(many, {{1, x}, {2, x}, {3, y}, {4, y}, {5, y}}, now);
        CHECK(r3.reused.size() == 2 && r3.reused[0].size() == 3 && r3.reused[1].size() == 2);
        CHECK(r3.score && *r3.score == 0);  // all reused
    }

    // --- Nothing checked: no score; empty vault: nothing at all ---
    {
        const AuditReport none = audit_vault({make(1, true, 0)}, {}, 100);
        CHECK(!none.score && none.with_password == 1 && none.checked == 0 && none.issues() == 0);
        const AuditReport empty = audit_vault({}, {}, 100);
        CHECK(!empty.score && empty.issues() == 0);
        const AuditReport all{};
        CHECK(all.issues() == 0);
    }

    // --- Every one fine: 100 ---
    {
        PasswordCheck a{Strength::Strong, {}};
        a.fingerprint[0] = 1;
        PasswordCheck b{Strength::VeryStrong, {}};
        b.fingerprint[0] = 2;
        const AuditReport r = audit_vault({make(1, true, 100), make(2, true, 100)}, {{1, a}, {2, b}}, 200);
        CHECK(r.score && *r.score == 100 && r.issues() == 0);
    }

    return vault::test::result();
}
