// Vault health (R4): fingerprints, weak / reused / old / no-password, and the score.
// The Security Center (R5): fair apart from weak, unreadable, buckets, recommendations and their
// Review searches, the checks. Synthetic passwords only.
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "check.h"
#include "core/init.h"
#include "core/search.h"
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
        CHECK(r.weak.empty());                                  // R5: Weak only
        CHECK((r.fair == std::vector<std::int64_t>{2}));        // Fair on its own
        CHECK(r.reused.size() == 1 && (r.reused[0] == std::vector<std::int64_t>{3, 4}));
        CHECK(r.reused_count() == 2);
        CHECK((r.old == std::vector<std::int64_t>{4}));
        CHECK((r.no_password == std::vector<std::int64_t>{5}));
        CHECK((r.no_website == std::vector<std::int64_t>{1, 2, 3, 4, 5, 6, 7}));  // make() sets no url
        CHECK(r.unreadable.empty());
        CHECK(r.total == 7);
        CHECK(r.with_password == 6);
        CHECK(r.checked == 5);
        CHECK(r.checking());             // 7 is not checked yet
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
        CHECK(!r.checking());
    }

    // --- R5: weak and fair apart, unreadable, the chart's buckets, the flags for the search ---
    {
        const std::int64_t now = 2'000'000'000;
        const auto site = [now](std::int64_t id, bool has_password) {
            Entry e = make(id, has_password, now);
            e.url = "https://site" + std::to_string(id) + ".example";
            return e;
        };
        const std::vector<Entry> entries = {
            site(1, true),        // weak
            site(2, true),        // fair
            site(3, true),        // weak, and reused with 4: counted as reused in the chart
            site(4, true),        // strong, reused with 3
            site(5, true),        // very strong
            make(6, false, now),  // no password, no website
            site(7, true),        // could not be decrypted (a stale check is ignored)
            site(8, true),        // not checked yet
        };
        const auto check = [](Strength strength, unsigned char print) {
            PasswordCheck c{strength, {}};
            c.fingerprint[0] = print;
            return c;
        };
        const std::unordered_map<std::int64_t, PasswordCheck> checks = {
            {1, check(Strength::Weak, 1)},   {2, check(Strength::Fair, 2)},
            {3, check(Strength::Weak, 3)},   {4, check(Strength::Strong, 3)},
            {5, check(Strength::VeryStrong, 5)}, {7, check(Strength::Strong, 7)}};
        const AuditReport r = audit_vault(entries, checks, now, {7});
        CHECK((r.weak == std::vector<std::int64_t>{1, 3}));
        CHECK((r.fair == std::vector<std::int64_t>{2}));
        CHECK(r.reused_count() == 2);
        CHECK((r.unreadable == std::vector<std::int64_t>{7}));
        CHECK((r.no_website == std::vector<std::int64_t>{6}));
        CHECK(r.old.empty());
        CHECK(r.total == 8 && r.with_password == 7);
        CHECK(r.checked == 5);           // 1 to 5: not 7 (unreadable) nor 8 (not yet)
        CHECK(r.healthy == 1);           // 5
        CHECK(r.score && *r.score == 20);
        CHECK(r.checking());             // 8 is still waiting
        CHECK(r.issues() == 5);          // 1, 2, 3, 4, 6

        const PasswordBuckets b = password_buckets(r);
        CHECK(b.strong == 1 && b.fair == 1 && b.weak == 1 && b.reused == 2);
        CHECK(b.no_password == 1 && b.unreadable == 1 && b.unchecked == 1);
        CHECK(b.total() == r.total);

        const PasswordFlags flags = password_flags(r);
        CHECK((flags.weak == std::unordered_set<std::int64_t>{1, 3}));
        CHECK((flags.fair == std::unordered_set<std::int64_t>{2}));
        CHECK((flags.reused == std::unordered_set<std::int64_t>{3, 4}));
        CHECK(flags == password_flags(r));
        PasswordFlags changed = flags;
        changed.reused.erase(3);
        CHECK(changed != flags);

        // Each recommendation's Review search lists exactly the credentials it counts.
        const auto listed = [&entries, &flags, now](const std::string& text) {
            SearchQuery query = parse_search(text);
            query.now = now;
            query.password_flags = std::make_shared<const PasswordFlags>(flags);
            std::vector<std::int64_t> ids;
            for (const Entry& entry : entries) {
                if (search_entry(entry, query, "").matched) {
                    ids.push_back(entry.id);
                }
            }
            return ids;
        };
        const std::vector<RecommendationItem> todo = recommendations(r);
        CHECK(todo.size() == 5);  // no old passwords here
        CHECK(todo[0].kind == Recommendation::UpdateReused && todo[0].count == 2);
        CHECK(todo[1].kind == Recommendation::StrengthenWeak && todo[1].count == 2);
        CHECK(todo[2].kind == Recommendation::ImproveFair && todo[2].count == 1);
        CHECK(todo[3].kind == Recommendation::AddPasswords && todo[3].count == 1);
        CHECK(todo[4].kind == Recommendation::AddWebsites && todo[4].count == 1);
        for (const RecommendationItem& item : todo) {
            CHECK(static_cast<int>(listed(review_filter(item.kind)).size()) == item.count);
        }
        CHECK((listed("is:weak") == std::vector<std::int64_t>{1, 3}));
        CHECK((listed("is:fair") == std::vector<std::int64_t>{2}));
        CHECK((listed("is:reused") == std::vector<std::int64_t>{3, 4}));
        CHECK((listed("is:weak is:reused") == std::vector<std::int64_t>{3}));  // both must hold
        CHECK(listed("is:old").empty());
    }

    // --- R5: old passwords are recommended and found by is:old ---
    {
        const std::int64_t now = 2'000'000'000;
        const std::vector<Entry> entries = {make(1, true, now - 2 * kOldPasswordSeconds),
                                            make(2, true, now - kOldPasswordSeconds),
                                            make(3, true, now - kOldPasswordSeconds + 1), make(4, false, 0)};
        const AuditReport r = audit_vault(entries, {}, now);
        CHECK((r.old == std::vector<std::int64_t>{1, 2}));
        const std::vector<RecommendationItem> todo = recommendations(r);
        CHECK(todo.size() == 3);
        CHECK(todo[0].kind == Recommendation::ChangeOld && todo[0].count == 2);
        CHECK(todo[1].kind == Recommendation::AddPasswords && todo[1].count == 1);
        CHECK(todo[2].kind == Recommendation::AddWebsites && todo[2].count == 4);
        SearchQuery old = parse_search(review_filter(Recommendation::ChangeOld));
        CHECK(!search_entry(entries[0], old, "").matched);  // now = 0: can't tell, nothing
        old.now = now;
        CHECK(search_entry(entries[0], old, "").matched);
        CHECK(search_entry(entries[1], old, "").matched);   // exactly a year counts
        CHECK(!search_entry(entries[2], old, "").matched);
        CHECK(!search_entry(entries[3], old, "").matched);  // no password: never old
        // Nothing to recommend in an empty vault.
        CHECK(recommendations(audit_vault({}, {}, now)).empty());
    }

    // --- R5: the Review searches, read back by the search language ---
    {
        CHECK(parse_search(review_filter(Recommendation::UpdateReused)).reused_only);
        CHECK(parse_search(review_filter(Recommendation::StrengthenWeak)).weak_only);
        CHECK(parse_search(review_filter(Recommendation::ImproveFair)).fair_only);
        CHECK(parse_search(review_filter(Recommendation::ChangeOld)).old_only);
        CHECK(parse_search(review_filter(Recommendation::AddPasswords)).without_password);
        CHECK(parse_search(review_filter(Recommendation::AddWebsites)).without_website);
    }

    // --- R5: buckets: every credential exactly once, whatever the mix ---
    {
        std::uint32_t seed = 12345;
        const auto next = [&seed](std::uint32_t below) {
            seed = seed * 1664525u + 1013904223u;  // a fixed sequence: the test is the same every run
            return (seed >> 8) % below;
        };
        for (int round = 0; round < 50; ++round) {
            std::vector<Entry> entries;
            std::unordered_map<std::int64_t, PasswordCheck> checks;
            std::unordered_set<std::int64_t> unreadable;
            const auto count = static_cast<std::int64_t>(next(40));
            for (std::int64_t id = 1; id <= count; ++id) {
                entries.push_back(make(id, next(5) != 0, 0));
                const std::uint32_t what = next(10);
                if (what < 7) {
                    PasswordCheck c{static_cast<Strength>(next(6)), {}};
                    c.fingerprint[0] = static_cast<unsigned char>(next(12));  // a few shared by chance
                    checks[id] = c;
                } else if (what == 7) {
                    unreadable.insert(id);
                }
            }
            const AuditReport r = audit_vault(entries, checks, 0, unreadable);
            const PasswordBuckets b = password_buckets(r);
            CHECK(b.total() == static_cast<int>(entries.size()));
            CHECK(b.strong >= 0 && b.fair >= 0 && b.weak >= 0 && b.unchecked >= 0);
            CHECK(b.strong == r.healthy);
            CHECK(b.reused == r.reused_count());
        }
    }

    // --- D1: one credential's Security tab ---
    {
        CHECK(site_safety("") == SiteSafety::None);
        CHECK(site_safety("HTTPS://mail.example.com") == SiteSafety::Secure);
        CHECK(site_safety("http://mail.example.com") == SiteSafety::NotSecure);
        CHECK(site_safety("mail.example.com") == SiteSafety::Unknown);

        Entry mail;
        mail.id = 1;
        mail.has_password = true;
        mail.url = "https://mail.example.com";
        mail.created_at = 1'800'000'000;
        mail.password_changed_at = 1'800'000'000;
        AuditReport report;
        report.reused = {{1, 3, 2}};
        std::unordered_map<std::int64_t, PasswordCheck> found;
        found[1] = PasswordCheck{Strength::Strong, {}};
        const std::int64_t later = 1'800'000'000 + 10 * 24 * 60 * 60;
        CredentialSecurity one = credential_security(mail, report, found, later);
        CHECK(one.checked && one.strength == Strength::Strong && one.site == SiteSafety::Secure);
        CHECK((one.reused_with == std::vector<std::int64_t>{3, 2}) && !one.old && one.password_set_at == 1'800'000'000);
        CHECK(!one.fine());  // reused
        report.reused.clear();
        CHECK(credential_security(mail, report, found, later).fine());
        CHECK(!credential_security(mail, report, found, later + kOldPasswordSeconds).fine());  // old
        report.unreadable = {1};
        const CredentialSecurity damaged = credential_security(mail, report, found, later);
        CHECK(damaged.unreadable && !damaged.checked && !damaged.fine());
        Entry none = mail;
        none.has_password = false;
        const CredentialSecurity empty = credential_security(none, AuditReport{}, found, later);
        CHECK(!empty.has_password && !empty.checked && !empty.fine());
    }

    // --- M17: the overall score is 100 only when nothing needs a look ---
    {
        AuditReport fine;
        fine.score = 100;
        SecurityChecks good;
        good.master = CheckState::Pass;
        good.uniqueness = CheckState::Pass;
        good.recovery = CheckState::Pass;
        CHECK(overall_score(fine, good, CheckState::Pass) == 100);
        CHECK(overall_score(AuditReport{}, good, CheckState::Pass) == std::nullopt);  // nothing checked yet
        SecurityChecks noLock = good;
        noLock.auto_lock = CheckState::Warn;
        CHECK(overall_score(fine, noLock, CheckState::Pass) == 99);   // auto-lock off
        SecurityChecks weakMaster = good;
        weakMaster.master = CheckState::Warn;
        CHECK(overall_score(fine, weakMaster, CheckState::Pass) == 99);
        CHECK(overall_score(fine, good, CheckState::Warn) == 99);     // no recent backup
        SecurityChecks unknown = good;
        unknown.master = CheckState::Pending;                         // not known is not a problem
        CHECK(overall_score(fine, unknown, CheckState::Pass) == 100);
        AuditReport oldOne = fine;
        oldOne.old.push_back(7);                                      // an old password: an issue
        CHECK(overall_score(oldOne, good, CheckState::Pass) == 99);
        AuditReport lower = fine;
        lower.score = 80;
        CHECK(overall_score(lower, noLock, CheckState::Pass) == 80);  // below 99 it stays as it is
    }

    // --- R5: percentages, health words ---
    {
        CHECK(percent_tenths(24, 28) == 857);  // 85.7%
        CHECK(percent_tenths(2, 28) == 71);    // 7.1%
        CHECK(percent_tenths(1, 8) == 125);    // 12.5%
        CHECK(percent_tenths(2, 3) == 667);    // rounded half up
        CHECK(percent_tenths(1, 3) == 333);
        CHECK(percent_tenths(0, 28) == 0);
        CHECK(percent_tenths(28, 28) == 1000);
        CHECK(percent_tenths(5, 0) == 0);      // nothing to share
        CHECK(health_level(100) == HealthLevel::Excellent);
        CHECK(health_level(90) == HealthLevel::Excellent);
        CHECK(health_level(89) == HealthLevel::Good);
        CHECK(health_level(75) == HealthLevel::Good);
        CHECK(health_level(74) == HealthLevel::Fair);
        CHECK(health_level(50) == HealthLevel::Fair);
        CHECK(health_level(49) == HealthLevel::AtRisk);
        CHECK(health_level(0) == HealthLevel::AtRisk);
    }

    // --- R5: the Security Checks ---
    {
        PasswordCheck a{Strength::Strong, {}};
        a.fingerprint[0] = 1;
        PasswordCheck b{Strength::Strong, {}};
        b.fingerprint[0] = 2;
        const std::vector<Entry> two = {make(1, true, 0), make(2, true, 0)};
        const AuditReport done = audit_vault(two, {{1, a}, {2, b}}, 0);
        const AuditReport half = audit_vault(two, {{1, a}}, 0);
        const AuditReport shared = audit_vault(two, {{1, a}, {2, a}}, 0);
        const AuditReport damaged = audit_vault(two, {{1, a}}, 0, {2});

        SecurityChecks c = security_checks(done, std::nullopt, 5);
        CHECK(c.master == CheckState::Pending);  // not known: checked at unlock
        CHECK(c.encryption == CheckState::Pass);
        CHECK(c.auto_lock == CheckState::Pass);
        CHECK(c.uniqueness == CheckState::Pass);
        CHECK(c.integrity == CheckState::Pass);
        CHECK(c.recovery == CheckState::Warn);  // no recovery key (R6)
        CHECK(security_checks(done, std::nullopt, 5, true).recovery == CheckState::Pass);
        // B1: a backup in the last 30 days.
        const std::int64_t now = 1'800'000'000;
        const std::int64_t day = 24 * 60 * 60;
        CHECK(backup_check(0, now) == CheckState::Warn);
        CHECK(backup_check(now - day, now) == CheckState::Pass);
        CHECK(backup_check(now - 29 * day, now) == CheckState::Pass);
        CHECK(backup_check(now - 30 * day, now) == CheckState::Warn);
        CHECK(backup_check(now + day, now) == CheckState::Pass);  // a clock set back: not nagged
        CHECK(security_checks(done, Strength::Strong, 5).master == CheckState::Pass);
        CHECK(security_checks(done, Strength::Excellent, 5).master == CheckState::Pass);
        CHECK(security_checks(done, Strength::Good, 5).master == CheckState::Warn);
        CHECK(security_checks(done, Strength::Weak, 5).master == CheckState::Warn);
        CHECK(security_checks(done, std::nullopt, 0).auto_lock == CheckState::Warn);  // off
        CHECK(security_checks(half, std::nullopt, 5).uniqueness == CheckState::Pending);  // still checking
        CHECK(security_checks(shared, std::nullopt, 5).uniqueness == CheckState::Warn);
        const SecurityChecks bad = security_checks(damaged, std::nullopt, 5);
        CHECK(bad.integrity == CheckState::Fail);
        CHECK(bad.uniqueness == CheckState::Pass);  // the readable ones are all checked
        CHECK(!damaged.checking());
        CHECK(security_checks(audit_vault({}, {}, 0), std::nullopt, 5).uniqueness == CheckState::Pass);
    }

    return vault::test::result();
}
