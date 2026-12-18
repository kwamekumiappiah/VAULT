#pragma once

#include <vector>

#include "core/entry.h"

namespace vault::core {

// Synthetic sample data for tests (the app itself uses the vault file since M16).
// Never real sites, real accounts or real passwords.
std::vector<Category> demo_categories();
std::vector<Entry> demo_entries();

}  // namespace vault::core
