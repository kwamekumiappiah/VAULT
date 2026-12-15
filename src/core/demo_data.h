#pragma once

#include <vector>

#include "core/entry.h"

namespace vault::core {

// TEMPORARY: synthetic demo data for the UI until real storage (M14).
// Never real sites, real accounts or real passwords.
std::vector<Category> demo_categories();
std::vector<Entry> demo_entries();

}  // namespace vault::core
