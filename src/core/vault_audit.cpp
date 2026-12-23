#include "core/vault_audit.h"

#include <sodium.h>

#include <algorithm>
#include <map>
#include <set>
#include <utility>

#include "core/text_rules.h"  // ascii_lower

namespace vault::core {

std::optional<Fingerprint> password_fingerprint(const crypto::SecureKey& key, std::string_view password) {
    if (key.empty()) {
        return std::nullopt;
    }
    const crypto::SecureKey::Access access(key);
    Fingerprint out{};
    if (crypto_generichash(out.data(), out.size(), reinterpret_cast<const unsigned char*>(password.data()),
                           password.size(), access.data(), crypto::SecureKey::Access::size())
        != 0) {
        return std::nullopt;
    }
    return out;
}

int AuditReport::issues() const {
    std::set<std::int64_t> ids(weak.begin(), weak.end());
    ids.insert(fair.begin(), fair.end());
    ids.insert(old.begin(), old.end());
    ids.insert(no_password.begin(), no_password.end());
    for (const std::vector<std::int64_t>& group : reused) {
        ids.insert(group.begin(), group.end());
    }
    return static_cast<int>(ids.size());
}

int AuditReport::reused_count() const {
    std::size_t count = 0;
    for (const std::vector<std::int64_t>& group : reused) {
        count += group.size();  // the groups never share a credential
    }
    return static_cast<int>(count);
}

bool AuditReport::checking() const {
    return checked + static_cast<int>(unreadable.size()) < with_password;
}

AuditReport audit_vault(const std::vector<Entry>& entries,
                        const std::unordered_map<std::int64_t, PasswordCheck>& checks, std::int64_t now,
                        const std::unordered_set<std::int64_t>& unreadable) {
    AuditReport report;
    report.total = static_cast<int>(entries.size());
    // Groups by fingerprint; std::map keeps the result the same from run to run.
    std::map<Fingerprint, std::vector<std::int64_t>> by_fingerprint;
    std::vector<const Entry*> old;

    for (const Entry& entry : entries) {
        if (entry.url.empty()) {
            report.no_website.push_back(entry.id);
        }
        if (!entry.has_password) {
            report.no_password.push_back(entry.id);
            continue;
        }
        ++report.with_password;
        if (password_is_old(entry, now)) {
            old.push_back(&entry);
        }
        if (unreadable.count(entry.id) != 0) {
            report.unreadable.push_back(entry.id);
            continue;  // can't be checked
        }
        const auto check = checks.find(entry.id);
        if (check == checks.end()) {
            continue;  // not checked yet
        }
        ++report.checked;
        if (check->second.strength == Strength::Weak) {
            report.weak.push_back(entry.id);
        } else if (check->second.strength == Strength::Fair) {
            report.fair.push_back(entry.id);
        }
        by_fingerprint[check->second.fingerprint].push_back(entry.id);
    }

    std::set<std::int64_t> reused;
    for (auto& [fingerprint, ids] : by_fingerprint) {
        if (ids.size() >= 2) {
            reused.insert(ids.begin(), ids.end());
            report.reused.push_back(std::move(ids));
        }
    }
    std::stable_sort(report.reused.begin(), report.reused.end(),
                     [](const auto& a, const auto& b) { return a.size() > b.size(); });

    std::stable_sort(old.begin(), old.end(),
                     [](const Entry* a, const Entry* b) { return password_date(*a) < password_date(*b); });
    for (const Entry* entry : old) {
        report.old.push_back(entry->id);
    }

    for (const Entry& entry : entries) {
        const auto check = checks.find(entry.id);
        if (entry.has_password && check != checks.end() && unreadable.count(entry.id) == 0 &&
            check->second.strength >= Strength::Good && reused.count(entry.id) == 0) {
            ++report.healthy;
        }
    }
    if (report.checked > 0) {
        report.score = report.healthy * 100 / report.checked;
    }
    return report;
}

// --- The Security Center (R5) ---

HealthLevel health_level(int score) {
    if (score >= 90) {
        return HealthLevel::Excellent;
    }
    if (score >= 75) {
        return HealthLevel::Good;
    }
    return score >= 50 ? HealthLevel::Fair : HealthLevel::AtRisk;
}

int PasswordBuckets::total() const {
    return strong + fair + weak + reused + no_password + unreadable + unchecked;
}

PasswordBuckets password_buckets(const AuditReport& report) {
    std::set<std::int64_t> reused;
    for (const std::vector<std::int64_t>& group : report.reused) {
        reused.insert(group.begin(), group.end());
    }
    const auto not_reused = [&reused](const std::vector<std::int64_t>& ids) {
        return static_cast<int>(
            std::count_if(ids.begin(), ids.end(), [&reused](std::int64_t id) { return reused.count(id) == 0; }));
    };
    PasswordBuckets buckets;
    buckets.strong = report.healthy;
    buckets.fair = not_reused(report.fair);
    buckets.weak = not_reused(report.weak);
    buckets.reused = static_cast<int>(reused.size());
    buckets.no_password = static_cast<int>(report.no_password.size());
    buckets.unreadable = static_cast<int>(report.unreadable.size());
    buckets.unchecked = report.with_password - report.checked - buckets.unreadable;
    return buckets;
}

int percent_tenths(int part, int total) {
    if (total <= 0) {
        return 0;
    }
    const long long scaled = static_cast<long long>(part) * 1000 + total / 2;
    return static_cast<int>(scaled / total);
}

std::vector<RecommendationItem> recommendations(const AuditReport& report) {
    const std::pair<Recommendation, int> all[] = {
        {Recommendation::UpdateReused, report.reused_count()},
        {Recommendation::StrengthenWeak, static_cast<int>(report.weak.size())},
        {Recommendation::ImproveFair, static_cast<int>(report.fair.size())},
        {Recommendation::ChangeOld, static_cast<int>(report.old.size())},
        {Recommendation::AddPasswords, static_cast<int>(report.no_password.size())},
        {Recommendation::AddWebsites, static_cast<int>(report.no_website.size())},
    };
    std::vector<RecommendationItem> out;
    for (const auto& [kind, count] : all) {
        if (count > 0) {
            out.push_back({kind, count});
        }
    }
    return out;
}

const char* review_filter(Recommendation kind) {
    switch (kind) {
    case Recommendation::UpdateReused:   return "is:reused";
    case Recommendation::StrengthenWeak: return "is:weak";
    case Recommendation::ImproveFair:    return "is:fair";
    case Recommendation::ChangeOld:      return "is:old";
    case Recommendation::AddPasswords:   return "no:password";
    case Recommendation::AddWebsites:    return "no:website";
    }
    return "";
}

SecurityChecks security_checks(const AuditReport& report, std::optional<Strength> master, int auto_lock_minutes,
                               bool has_recovery_key) {
    SecurityChecks checks;
    checks.recovery = has_recovery_key ? CheckState::Pass : CheckState::Warn;
    if (master) {
        checks.master = *master >= Strength::Strong ? CheckState::Pass : CheckState::Warn;
    }
    checks.auto_lock = auto_lock_minutes > 0 ? CheckState::Pass : CheckState::Warn;
    if (!report.reused.empty()) {
        checks.uniqueness = CheckState::Warn;
    } else {
        checks.uniqueness = report.checking() ? CheckState::Pending : CheckState::Pass;
    }
    checks.integrity = report.unreadable.empty() ? CheckState::Pass : CheckState::Fail;
    return checks;
}

CheckState backup_check(std::int64_t last_backup_at, std::int64_t now) {
    constexpr std::int64_t kDue = static_cast<std::int64_t>(kBackupDueDays) * 24 * 60 * 60;
    return last_backup_at > 0 && now - last_backup_at < kDue ? CheckState::Pass : CheckState::Warn;
}

std::optional<int> overall_score(const AuditReport& report, const SecurityChecks& checks, CheckState backup) {
    if (!report.score) {
        return std::nullopt;
    }
    const auto problem = [](CheckState state) { return state == CheckState::Warn || state == CheckState::Fail; };
    const bool anything = report.issues() > 0 || !report.unreadable.empty() || problem(checks.master) ||
                          problem(checks.encryption) || problem(checks.auto_lock) || problem(checks.uniqueness) ||
                          problem(checks.integrity) || problem(checks.recovery) || problem(backup);
    return anything ? std::min(*report.score, 99) : *report.score;
}

SiteSafety site_safety(const std::string& url) {
    if (url.empty()) {
        return SiteSafety::None;
    }
    const std::string lower = ascii_lower(url.substr(0, 8));
    if (lower.rfind("https://", 0) == 0) {
        return SiteSafety::Secure;
    }
    if (lower.rfind("http://", 0) == 0) {
        return SiteSafety::NotSecure;
    }
    return SiteSafety::Unknown;
}

bool CredentialSecurity::fine() const {
    return has_password && !unreadable && checked && strength >= Strength::Good && reused_with.empty() && !old &&
           (site == SiteSafety::Secure || site == SiteSafety::None);
}

CredentialSecurity credential_security(const Entry& entry, const AuditReport& report,
                                       const std::unordered_map<std::int64_t, PasswordCheck>& checks,
                                       std::int64_t now) {
    CredentialSecurity result;
    result.has_password = entry.has_password;
    result.site = site_safety(entry.url);
    if (!entry.has_password) {
        return result;
    }
    result.unreadable = std::find(report.unreadable.begin(), report.unreadable.end(), entry.id) != report.unreadable.end();
    if (const auto found = checks.find(entry.id); found != checks.end() && !result.unreadable) {
        result.checked = true;
        result.strength = found->second.strength;
    }
    for (const std::vector<std::int64_t>& group : report.reused) {
        if (std::find(group.begin(), group.end(), entry.id) != group.end()) {
            for (const std::int64_t other : group) {
                if (other != entry.id) {
                    result.reused_with.push_back(other);
                }
            }
        }
    }
    result.old = password_is_old(entry, now);
    result.password_set_at = password_date(entry);
    return result;
}

PasswordFlags password_flags(const AuditReport& report) {
    PasswordFlags flags;
    flags.weak.insert(report.weak.begin(), report.weak.end());
    flags.fair.insert(report.fair.begin(), report.fair.end());
    for (const std::vector<std::int64_t>& group : report.reused) {
        flags.reused.insert(group.begin(), group.end());
    }
    return flags;
}

}  // namespace vault::core
