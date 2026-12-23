// Tests for the command palette's search over settings, pages and actions (S2).
#include <string>
#include <vector>

#include "core/command_search.h"
#include "check.h"

using vault::core::Command;
using vault::core::search_commands;

int main() {
    const std::vector<Command> commands = {
        {"Theme", "Appearance", "dark light colour mode"},                              // 0
        {"Clear copied passwords after", "Security & Privacy", "clipboard timeout"},   // 1
        {"Auto-lock after", "Auto-Lock", "idle timeout away"},                         // 2
        {"Import Data", "From Chrome, Bitwarden, 1Password and others", "csv"},        // 3
        {"Backup Vault", "Save an encrypted copy", "usb copy save"},                   // 4
    };

    // Nothing typed: nothing (the palette lists its own starting lines).
    CHECK(search_commands(commands, "").empty());
    CHECK(search_commands(commands, "   ").empty());

    // By name, any capitals; the letters found are marked.
    auto found = search_commands(commands, "THEME");
    CHECK(found.size() == 1 && found[0].index == 0);
    CHECK(found[0].marks.size() == 1 && found[0].marks[0].first == 0 && found[0].marks[0].second == 5);

    // By a hidden word, and by its detail: nothing marked in the name.
    found = search_commands(commands, "dark");
    CHECK(found.size() == 1 && found[0].index == 0 && found[0].marks.empty());
    found = search_commands(commands, "bitwarden");
    CHECK(found.size() == 1 && found[0].index == 3);

    // Every word must be found somewhere.
    found = search_commands(commands, "clear clipboard");
    CHECK(found.size() == 1 && found[0].index == 1);
    CHECK(search_commands(commands, "clear zebra").empty());

    // Name counts more than keywords: "copy" is in Backup's keywords and Clear's... name has "copied";
    // "timeout" is a keyword of two: they keep their order.
    found = search_commands(commands, "timeout");
    CHECK(found.size() == 2 && found[0].index == 1 && found[1].index == 2);
    found = search_commands(commands, "backup");
    CHECK(!found.empty() && found[0].index == 4);
    found = search_commands(commands, "lock");
    CHECK(!found.empty() && found[0].index == 2);  // the start of a word in its name

    // A small typo is allowed.
    found = search_commands(commands, "thmee");
    CHECK(found.empty() || found[0].index == 0);
    found = search_commands(commands, "clipbaord");
    CHECK(found.size() == 1 && found[0].index == 1);

    return vault::test::result();
}
