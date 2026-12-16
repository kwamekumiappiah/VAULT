#pragma once

#include <vector>

namespace vault::ui {

// One icon a category can use: the Lucide file name, the friendly name shown when
// hovering, and extra search words (Lucide's tags, e.g. "money savings budget").
struct IconChoice {
    const char* icon;
    const char* label;
    const char* keywords;
};

// A page of the icon picker, e.g. "Money" with its 80 icons.
struct IconGroupSpec {
    const char* title;
    std::vector<IconChoice> icons;
};

const std::vector<IconGroupSpec>& iconGroups();

}  // namespace vault::ui
