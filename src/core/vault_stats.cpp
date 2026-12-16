#include "core/vault_stats.h"

namespace vault::core {

std::size_t VaultCounts::in_category(std::int64_t category_id) const {
    const auto it = per_category.find(category_id);
    return it == per_category.end() ? 0 : it->second;
}

VaultCounts count_entries(const std::vector<Entry>& entries) {
    VaultCounts counts;
    counts.all = entries.size();
    for (const Entry& entry : entries) {
        if (entry.favorite) {
            ++counts.favorites;
        }
        if (entry.category_id) {
            ++counts.per_category[*entry.category_id];
        } else {
            ++counts.uncategorized;
        }
    }
    return counts;
}

}  // namespace vault::core
