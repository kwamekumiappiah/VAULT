#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "check.h"
#include "core/entry_edit.h"

using namespace vault::core;

namespace {

// Synthetic test data only: never real names, sites or passwords.
Entry make_entry(std::int64_t id, const std::string& title) {
    Entry e;
    e.id = id;
    e.title = title;
    e.username = "demo_user";
    e.has_password = true;
    e.url = "https://demo" + std::to_string(id) + ".example.com";
    e.category_id = 2;
    e.tags = {"Demo"};
    e.created_at = 100;
    e.updated_at = 200;
    e.last_used_at = 300;
    return e;
}

EntryDraft valid_draft() {
    EntryDraft d;
    d.title = "Demo Site";
    d.username = "demo_user";
    d.password = "not-a-real-pw";
    d.url = "demo.example.com";
    d.category_id = 1;
    d.tags = {"Test"};
    return d;
}

std::vector<std::int64_t> ids(const std::vector<Entry>& entries) {
    std::vector<std::int64_t> out;
    for (const Entry& e : entries) {
        out.push_back(e.id);
    }
    return out;
}

}  // namespace

int main() {
    // --- Websites ---
    CHECK(normalize_website("") == "");
    CHECK(normalize_website("   ") == "");
    CHECK(normalize_website("demo.example.com") == "https://demo.example.com");
    CHECK(normalize_website("  demo.example.com/login ") == "https://demo.example.com/login");
    CHECK(normalize_website("demo.example.com:8443/x") == "https://demo.example.com:8443/x");  // a port
    CHECK(normalize_website("http://demo.example.com") == "http://demo.example.com");          // kept
    CHECK(normalize_website("javascript:alert(1)") == "javascript:alert(1)");  // left alone: refused below
    CHECK(normalize_website("mailto:demo@example.com") == "mailto:demo@example.com");

    // --- Validating a draft ---
    CHECK(validate_entry(valid_draft()) == EntryProblem::None);
    {
        EntryDraft d = valid_draft();
        d.title = "   ";
        CHECK(validate_entry(d) == EntryProblem::NoTitle);
        d.title = std::string(kMaxTitleLength, 'a');
        CHECK(validate_entry(d) == EntryProblem::None);  // exactly the limit is fine
        d.title += "a";
        CHECK(validate_entry(d) == EntryProblem::TitleTooLong);
        d.title = "\u2605\u2605";  // ★★
        CHECK(validate_entry(d) == EntryProblem::TitleNoLetters);
        d.title = "C++ Docs";
        CHECK(validate_entry(d) == EntryProblem::None);
    }
    {
        EntryDraft d = valid_draft();
        d.subtitle = std::string(kMaxSubtitleLength, 'd');
        CHECK(validate_entry(d) == EntryProblem::None);
        d.subtitle += "d";
        CHECK(validate_entry(d) == EntryProblem::SubtitleTooLong);
    }
    {
        EntryDraft d = valid_draft();
        for (const char* good : {"github.com", "https://mail.example.co.uk/login", "localhost:8080", "192.168.1.1",
                                 "http://10.0.0.1/admin", "caf\u00e9.example.fr"}) {
            d.url = good;
            CHECK(validate_entry(d) == EntryProblem::None);
        }
        d.url = "";
        CHECK(validate_entry(d) == EntryProblem::None);  // a website is optional
        for (const char* bad : {"javascript:alert(1)", "file:///C:/Windows/notepad.exe", "mailto:demo@example.com",
                                "ftp://demo.example.com", "https://", "demo example.com", "hello", "https://hello",
                                ".com", "example.", "example.c", "example.c0m", "-bad.example.com",
                                "999.1.1.1", "1.2.3"}) {
            d.url = bad;
            CHECK(validate_entry(d) == EntryProblem::BadWebsite);
        }
    }
    {
        EntryDraft d = valid_draft();
        d.tags.clear();
        for (std::size_t i = 0; i < kMaxTags; ++i) {
            d.tags.push_back("t" + std::to_string(i));
        }
        CHECK(validate_entry(d) == EntryProblem::None);
        d.tags.push_back("one too many");
        CHECK(validate_entry(d) == EntryProblem::TooManyTags);
    }

    // --- Tags ---
    const std::vector<std::string> existing = {"Streaming", "Work"};
    CHECK(validate_tag("Games", existing) == TagProblem::None);
    CHECK(validate_tag("  ", existing) == TagProblem::Empty);
    CHECK(validate_tag(std::string(kMaxTagLength + 1, 'x'), existing) == TagProblem::TooLong);
    CHECK(validate_tag("!!!", existing) == TagProblem::NoLetters);
    CHECK(validate_tag(" streaming ", existing) == TagProblem::Duplicate);  // case and spaces
    {
        std::vector<std::string> full;
        for (std::size_t i = 0; i < kMaxTags; ++i) {
            full.push_back("t" + std::to_string(i));
        }
        CHECK(validate_tag("another", full) == TagProblem::TooMany);
    }

    // --- Adding ---
    {
        std::vector<Entry> entries = {make_entry(1, "A"), make_entry(7, "B")};
        EntryDraft d = valid_draft();
        d.title = "  New Demo  ";
        d.tags = {" Test ", "  ", "Other"};
        const std::int64_t id = add_entry(entries, d, 5000);
        CHECK(id == 8);                                     // the next free id
        CHECK((ids(entries) == std::vector<std::int64_t>{8, 1, 7}));  // at the top
        CHECK(entries[0].title == "New Demo");              // trimmed
        CHECK(entries[0].url == "https://demo.example.com");  // normalized
        CHECK((entries[0].tags == std::vector<std::string>{"Test", "Other"}));  // cleaned
        CHECK(entries[0].created_at == 5000 && entries[0].updated_at == 5000);
        CHECK(!entries[0].favorite && entries[0].last_used_at == 0);
        CHECK(entries[0].has_password);                     // M16: from the draft's password
        CHECK(entries[0].password_changed_at == 5000);      // R4: its age starts now
        EntryDraft none = valid_draft();
        none.password.clear();
        add_entry(entries, none, 5100);
        CHECK(!entries[0].has_password && entries[0].password_changed_at == 0);
    }

    // --- Editing ---
    {
        std::vector<Entry> entries = {make_entry(1, "A"), make_entry(2, "B")};
        // No real change: "Updated" stays.
        CHECK(update_entry(entries, 2, draft_from(entries[1]), 9000));
        CHECK(entries[1].updated_at == 200);
        // A change: applied, "Updated" moves, the rest is kept.
        entries[1].favorite = true;
        EntryDraft d = draft_from(entries[1]);
        d.username = "demo_user_2";
        d.url = "demo2.example.com";
        CHECK(update_entry(entries, 2, d, 9000));
        CHECK(entries[1].username == "demo_user_2");
        CHECK(entries[1].url == "https://demo2.example.com");
        CHECK(entries[1].updated_at == 9000);
        CHECK(entries[1].created_at == 100);       // kept
        CHECK(entries[1].last_used_at == 300);     // kept
        CHECK(entries[1].favorite);                // kept
        CHECK((ids(entries) == std::vector<std::int64_t>{1, 2}));  // order kept
        // M16: the password itself is stored apart; the editor says when it changed.
        d.password = "  spaced  ";
        d.password_edited = true;
        CHECK(update_entry(entries, 2, d, 9100));
        CHECK(entries[1].has_password);
        CHECK(entries[1].password_changed_at == 9100);  // R4: a new password starts a new age
        {   // an edit that leaves the password alone keeps its age
            EntryDraft notes = draft_from(entries[1]);
            notes.notes = "changed notes";
            CHECK(update_entry(entries, 2, notes, 9150));
            CHECK(entries[1].password_changed_at == 9100 && entries[1].updated_at == 9150);
        }
        // Clearing the password clears has_password and counts as an edit.
        d.password.clear();
        CHECK(update_entry(entries, 2, d, 9200));
        CHECK(!entries[1].has_password && entries[1].updated_at == 9200);
        CHECK(entries[1].password_changed_at == 0);  // no password, no age
        // Not edited: the password stays as it is, whatever the draft's text.
        d.password_edited = false;
        entries[1].has_password = true;
        CHECK(update_entry(entries, 2, d, 9300));
        CHECK(entries[1].has_password && entries[1].updated_at == 9200);  // nothing changed
        d.password_edited = true;
        // Entries loaded from the vault have no password in memory: the editor says when the
        // password changed (password_edited), and that counts even if the text looks the same.
        entries[1].has_password = true;
        EntryDraft same_text = draft_from(entries[1]);
        same_text.password = "not-a-real-pw-new";
        same_text.password_edited = true;
        CHECK(update_entry(entries, 2, same_text, 9300));
        CHECK(entries[1].has_password && entries[1].updated_at == 9300);
        // Only the favourite changes: no edit, has_password untouched.
        EntryDraft star = draft_from(entries[1]);
        star.password = "not-a-real-pw-new";  // the editor fills the draft with the real password
        star.favorite = !star.favorite;
        CHECK(update_entry(entries, 2, star, 9400));
        CHECK(entries[1].updated_at == 9300 && entries[1].has_password);
        // Unknown id: nothing changes.
        CHECK(!update_entry(entries, 42, d, 9999));
    }

    // --- Tag history and suggestions ---
    {
        std::vector<Entry> entries = {make_entry(1, "A"), make_entry(2, "B"), make_entry(3, "C")};
        entries[0].tags = {"Work", "Streaming"};
        entries[1].tags = {"work", "  Games "};  // "work" is the same tag as "Work"
        entries[2].tags = {};
        const std::vector<std::string> known = tags_in_use(entries);
        CHECK((known == std::vector<std::string>{"Games", "Streaming", "Work"}));  // once each, A to Z
        entries[0].tags.clear();
        entries[1].tags = {"Games"};
        CHECK((tags_in_use(entries) == std::vector<std::string>{"Games"}));  // no item has the others: gone

        const std::vector<std::string> pool = {"Banking", "Games", "Streaming", "Work"};
        CHECK((suggest_tags(pool, "", {}) == pool));                                   // nothing typed: all
        CHECK((suggest_tags(pool, "", {"games"}) == std::vector<std::string>{"Banking", "Streaming", "Work"}));
        CHECK((suggest_tags(pool, "  IN ", {}) == std::vector<std::string>{"Banking", "Streaming"}));  // contains
        CHECK((suggest_tags(pool, "s", {}) == std::vector<std::string>{"Streaming", "Games"}));  // starts-with first
        CHECK(suggest_tags(pool, "xyz", {}).empty());
    }

    // --- Deleting and Undo ---
    {
        std::vector<Entry> entries = {make_entry(1, "A"), make_entry(2, "B"), make_entry(3, "C")};
        entries[1].favorite = true;
        auto removed = remove_entry(entries, 2);
        CHECK(removed.has_value());
        CHECK(removed->position == 1);
        CHECK(removed->entry.title == "B");
        CHECK((ids(entries) == std::vector<std::int64_t>{1, 3}));
        CHECK(!remove_entry(entries, 42).has_value());

        const std::int64_t back = restore_entry(entries, *removed);
        CHECK(back == 2);
        CHECK((ids(entries) == std::vector<std::int64_t>{1, 2, 3}));  // the same place
        CHECK(entries[1].favorite && entries[1].tags == std::vector<std::string>{"Demo"});
        CHECK(entries[1].created_at == 100 && entries[1].updated_at == 200 && entries[1].last_used_at == 300);

        // The list got shorter in the meantime: it goes last.
        auto last = remove_entry(entries, 3);
        entries.erase(entries.begin());  // item 1 gone too
        restore_entry(entries, *last);
        CHECK((ids(entries) == std::vector<std::int64_t>{2, 3}));

        // Its id was reused by a new item: it gets a fresh one, so ids stay unique.
        auto gone = remove_entry(entries, 3);
        const std::int64_t reused = add_entry(entries, valid_draft(), 8000);
        CHECK(reused == 3);
        const std::int64_t fresh = restore_entry(entries, *gone);
        CHECK(fresh == 4);
        CHECK(entries.size() == 3);
    }

    // --- Username, website and password limits ---
    {
        EntryDraft d = valid_draft();
        d.username = std::string(kMaxUsernameLength, 'u');
        CHECK(validate_entry(d) == EntryProblem::None);
        d.username += "u";
        CHECK(validate_entry(d) == EntryProblem::UsernameTooLong);
        d.username = "  " + std::string(kMaxUsernameLength, 'u') + "  ";  // spaces around don't count
        CHECK(validate_entry(d) == EntryProblem::None);
        d.username.clear();
        for (std::size_t i = 0; i < kMaxUsernameLength; ++i) {
            d.username += "\xC3\xB1";  // ñ: two bytes, one character
        }
        CHECK(validate_entry(d) == EntryProblem::None);

        EntryDraft w = valid_draft();
        w.url = "https://example.com/" + std::string(kMaxWebsiteLength - 20, 'a');  // exactly the limit
        CHECK(validate_entry(w) == EntryProblem::None);
        w.url += "a";
        CHECK(validate_entry(w) == EntryProblem::WebsiteTooLong);

        EntryDraft p = valid_draft();
        p.password = std::string(kMaxStoredPasswordLength, 'p');
        CHECK(validate_entry(p) == EntryProblem::None);
        p.password += " ";  // a space is part of a password, so it counts
        CHECK(validate_entry(p) == EntryProblem::PasswordTooLong);
    }

    // --- Notes limit, favourite in the draft, usernames to suggest (E1) ---
    {
        EntryDraft d = valid_draft();
        d.notes = std::string(kMaxNotesLength, 'n');
        CHECK(validate_entry(d) == EntryProblem::None);
        d.notes += "n";
        CHECK(validate_entry(d) == EntryProblem::NotesTooLong);
        d.notes.clear();
        for (std::size_t i = 0; i < kMaxNotesLength; ++i) {
            d.notes += "\xC3\xA9";  // é: two bytes, one character
        }
        CHECK(validate_entry(d) == EntryProblem::None);

        std::vector<Entry> entries;
        EntryDraft fav = valid_draft();
        fav.favorite = true;
        const std::int64_t id = add_entry(entries, fav, 100);
        CHECK(entries[0].favorite);
        CHECK(draft_from(entries[0]).favorite);
        EntryDraft unstar = draft_from(entries[0]);
        unstar.favorite = false;
        CHECK(update_entry(entries, id, unstar, 200));
        CHECK(!entries[0].favorite);
        CHECK(entries[0].updated_at == 100);  // the star alone isn't an edit
        EntryDraft retitled = draft_from(entries[0]);
        retitled.title = "Demo Site Two";
        retitled.favorite = true;
        CHECK(update_entry(entries, id, retitled, 300));
        CHECK(entries[0].favorite && entries[0].updated_at == 300);

        std::vector<Entry> people(5);
        people[0].username = "demo_user";
        people[1].username = "zed@example.com";
        people[2].username = "Demo_User";  // same as the first, ignoring case
        people[3].username = "  ";         // blank: skipped
        people[4].username = "amy@example.com";
        const auto names = usernames_in_use(people);
        CHECK((names == std::vector<std::string>{"demo_user", "amy@example.com", "zed@example.com"}));
        CHECK(usernames_in_use({}).empty());
    }

    // --- Several at once (X1) ---
    {
        std::vector<Entry> entries = {make_entry(1, "Alpha"), make_entry(2, "Bravo"), make_entry(3, "Charlie"),
                                      make_entry(4, "Delta"), make_entry(5, "Echo")};
        // Move: only those that change are reported, with the new date.
        entries[3].category_id = 7;
        CHECK((move_entries(entries, {2, 4, 99}, 7, 9000) == std::vector<std::int64_t>{2}));
        CHECK(entries[1].category_id == 7 && entries[1].updated_at == 9000);
        CHECK(entries[3].updated_at == 200);  // already there: untouched
        CHECK((move_entries(entries, {2, 4}, std::nullopt, 9100) == std::vector<std::int64_t>{2, 4}));
        CHECK(!entries[1].category_id && !entries[3].category_id);
        // Favourites: dates stay.
        CHECK((set_favorites(entries, {1, 3}, true) == std::vector<std::int64_t>{1, 3}));
        CHECK(entries[0].favorite && entries[2].favorite && entries[0].updated_at == 200);
        CHECK(set_favorites(entries, {1}, true).empty());
        // Remove 2 and 4 (and an unknown id), then Undo: back exactly where they were.
        std::vector<RemovedEntry> removed = remove_entries(entries, {4, 2, 99});
        CHECK(removed.size() == 2);
        CHECK((ids(entries) == std::vector<std::int64_t>{1, 3, 5}));
        CHECK((restore_entries(entries, std::move(removed)) == std::vector<std::int64_t>{2, 4}));
        CHECK((ids(entries) == std::vector<std::int64_t>{1, 2, 3, 4, 5}));
        // The first and the last.
        removed = remove_entries(entries, {1, 5});
        CHECK((ids(entries) == std::vector<std::int64_t>{2, 3, 4}));
        restore_entries(entries, std::move(removed));
        CHECK((ids(entries) == std::vector<std::int64_t>{1, 2, 3, 4, 5}));
        CHECK(remove_entries(entries, {}).empty() && entries.size() == 5);
    }

    return vault::test::result();
}
