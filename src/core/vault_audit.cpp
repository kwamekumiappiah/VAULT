#include "core/vault_audit.h"

#include <sodium.h>

#include <algorithm>
#include <map>
#include <set>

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

std::int64_t password_date(const Entry& entry) {
    return entry.password_changed_at != 0 ? entry.password_changed_at : entry.created_at;
}

int AuditReport::issues() const {
    std::set<std::int64_t> ids(weak.begin(), weak.end());
    ids.insert(old.begin(), old.end());
    ids.insert(no_password.begin(), no_password.end());
    for (const std::vector<std::int64_t>& group : reused) {
        ids.insert(group.begin(), group.end());
    }
    return static_cast<int>(ids.size());
}

AuditReport audit_vault(const std::vector<Entry>& entries,
                        const std::unordered_map<std::int64_t, PasswordCheck>& checks, std::int64_t now) {
    AuditReport report;
    // Groups by fingerprint; std::map keeps the result the same from run to run.
    std::map<Fingerprint, std::vector<std::int64_t>> by_fingerprint;
    std::vector<const Entry*> old;

    for (const Entry& entry : entries) {
        if (!entry.has_password) {
            report.no_password.push_back(entry.id);
            continue;
        }
        ++report.with_password;
        if (now - password_date(entry) >= kOldPasswordSeconds) {
            old.push_back(&entry);
        }
        const auto check = checks.find(entry.id);
        if (check == checks.end()) {
            continue;  // not checked yet
        }
        ++report.checked;
        if (check->second.strength < Strength::Good) {
            report.weak.push_back(entry.id);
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
        if (entry.has_password && check != checks.end() && check->second.strength >= Strength::Good
            && reused.count(entry.id) == 0) {
            ++report.healthy;
        }
    }
    if (report.checked > 0) {
        report.score = report.healthy * 100 / report.checked;
    }
    return report;
}

}  // namespace vault::core
