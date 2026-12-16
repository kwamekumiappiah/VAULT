#include "core/demo_data.h"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>

namespace vault::core {

namespace {

constexpr std::int64_t kAccounts = 1;
constexpr std::int64_t kWork = 2;
constexpr std::int64_t kGaming = 3;
constexpr std::int64_t kFinance = 4;
constexpr std::int64_t kOthers = 5;

constexpr std::int64_t kStart = 1767225600;  // 2026-01-01 00:00 UTC (fake times)
constexpr std::int64_t kDay = 24 * 60 * 60;

Entry make(std::int64_t id, std::string title, std::string subtitle, std::string username,
           std::string url, std::int64_t category, bool favorite = false,
           std::vector<std::string> tags = {}, std::string notes = {}) {
    Entry e;
    e.id = id;
    e.title = std::move(title);
    e.subtitle = std::move(subtitle);
    e.username = std::move(username);
    // Synthetic password, e.g. "demo-Entry-007!". Never a real password.
    e.password = "demo-Entry-" + std::string(id < 10 ? "00" : "0") + std::to_string(id) + "!";
    e.url = std::move(url);
    e.category_id = category;
    e.favorite = favorite;
    e.tags = std::move(tags);
    e.notes = std::move(notes);
    e.created_at = kStart + id * 7 * kDay;          // one entry a week
    e.updated_at = e.created_at + (id % 5) * kDay;  // some edited a few days later
    return e;
}

}  // namespace

std::vector<Category> demo_categories() {
    return {
        {kAccounts, "Accounts", "user"},
        {kWork, "Work", "briefcase"},
        {kGaming, "Gaming", "gamepad-2"},
        {kFinance, "Finance", "wallet"},
        {kOthers, "Others", "layout-grid"},
    };
}

std::vector<Entry> demo_entries() {
    // Only reserved documentation domains (example.com/.org/.net, 192.0.2.x) and made-up names.
    return {
        make(1, "Example Mail", "Email", "demo_user@example.com", "https://mail.example.com", kAccounts, true, {"Personal"}, "Synthetic demo entry."),
        make(2, "Social Demo", "Social network", "demo.social", "https://social.example.org", kAccounts),
        make(3, "Photo Cloud Demo", "Photo storage", "demo_photos", "https://photos.example.net", kAccounts),
        make(4, "Streaming Demo", "Streaming service", "demo.viewer", "https://stream.example.com", kAccounts, true, {"Streaming", "Personal"}),
        make(5, "Music Demo", "Music streaming", "demo.listener", "https://music.example.org", kAccounts, false, {"Streaming"}),
        make(6, "Video Share Demo", "Video sharing", "demo_creator", "https://video.example.net", kAccounts),
        make(7, "News Reader Demo", "News subscription", "demo.reader", "https://news.example.com", kAccounts),
        make(8, "Forum Demo", "Community forum", "demo_poster", "https://forum.example.org", kAccounts),
        make(9, "Shopping Demo", "Online shop", "demo.shopper", "https://shop.example.com", kAccounts, true),
        make(10, "Travel Demo", "Travel bookings", "demo_traveler", "https://travel.example.net", kAccounts),
        make(11, "Recipe Box Demo", "Recipes", "demo.cook", "https://recipes.example.org", kAccounts),
        make(12, "Fitness Demo", "Fitness tracker", "demo_runner", "https://fitness.example.com", kAccounts),
        make(13, "Work Chat Demo", "Team chat", "demo.worker", "https://chat.example.net", kWork, true, {"Team"}, "Team workspace."),
        make(14, "Code Host Demo", "Code hosting", "demo-dev", "https://git.example.com", kWork, false, {"Development"}),
        make(15, "Project Tracker Demo", "Project management", "demo.pm", "https://tracker.example.org", kWork),
        make(16, "Office Suite Demo", "Documents", "demo.office", "https://docs.example.com", kWork),
        make(17, "Game Store Demo", "Game store", "demo_gamer", "https://games.example.com", kGaming, true),
        make(18, "Voice Chat Demo", "Gaming voice chat", "demo.player", "https://voice.example.org", kGaming),
        make(19, "Arcade Demo", "Online arcade", "demo_arcade", "https://arcade.example.net", kGaming),
        make(20, "Demo Bank", "Bank account", "demo_saver", "https://bank.example.com", kFinance, false, {}, "Test account only."),
        make(21, "Demo Brokerage", "Investments", "demo_investor", "https://invest.example.com", kFinance),
        make(22, "Wi-Fi Router Demo", "Home router", "admin", "http://192.0.2.1", kOthers, false, {"Home"}),
        make(23, "Tax Portal Demo", "Tax filing", "demo_taxpayer", "https://tax.example.org", kOthers),
        make(24, "Cloud Backup Demo", "Backups", "demo.backup", "https://backup.example.net", kOthers),
        make(25, "Smart Home Demo", "Smart home hub", "demo.home", "https://home.example.com", kOthers, false, {"Home"}),
        make(26, "Library Demo", "Library card", "demo_borrower", "https://library.example.org", kOthers),
        make(27, "Utility Bill Demo", "Electricity", "demo.utility", "https://power.example.net", kOthers),
        make(28, "Domain Host Demo", "Web hosting", "demo.host", "https://www.host.example.com:8443/panel", kOthers),
    };
}

}  // namespace vault::core
