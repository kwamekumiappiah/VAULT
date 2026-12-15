#include "core/demo_data.h"

namespace vault::core {

std::vector<Category> demo_categories() {
    return {{1, "Personal"}, {2, "Work"}, {3, "Finance"}};
}

std::vector<Entry> demo_entries() {
    // {id, title, username, password, url, notes, category_id}
    return {
        {1,  "Example Mail",         "demo_user@example.com", "demo-Mail-001!",   "https://mail.example.com",    "Synthetic demo entry.",   1},
        {2,  "Social Demo",          "demo.social",           "demo-Social-002!", "https://social.example.org",  "",                        1},
        {3,  "Photo Cloud Demo",     "demo_photos",           "demo-Photo-003!",  "https://photos.example.net",  "",                        1},
        {4,  "Work Chat Demo",       "demo.worker",           "demo-Chat-004!",   "https://chat.example.net",    "Team workspace.",         2},
        {5,  "Code Host Demo",       "demo-dev",              "demo-Code-005!",   "https://git.example.com",     "",                        2},
        {6,  "Project Tracker Demo", "demo.pm",               "demo-Track-006!",  "https://tracker.example.org", "",                        2},
        {7,  "Demo Bank",            "demo_saver",            "demo-Bank-007!",   "https://bank.example.com",    "Test account only.",      3},
        {8,  "Demo Brokerage",       "demo_investor",         "demo-Broker-008!", "https://invest.example.com",  "",                        3},
        {9,  "Tax Portal Demo",      "demo_taxpayer",         "demo-Tax-009!",    "https://tax.example.org",     "",                        3},
        {10, "Wi-Fi Router Demo",    "admin",                 "demo-Router-010!", "http://192.0.2.1",            "No category on purpose.", std::nullopt},
    };
}

}  // namespace vault::core
