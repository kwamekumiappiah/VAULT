#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "check.h"
#include "core/categories.h"
#include "core/entry_filter.h"
#include "core/vault_stats.h"

using namespace vault::core;

namespace {

std::vector<Category> sample_categories() {
    return {{1, "Personal", "user"}, {2, "Work", "briefcase"}, {5, "Finance", "wallet"}};
}

Entry make_entry(std::int64_t id, std::optional<std::int64_t> category) {  // synthetic
    Entry e;
    e.id = id;
    e.title = "Demo " + std::to_string(id);
    e.category_id = category;
    return e;
}

}  // namespace

int main() {
    const auto categories = sample_categories();

    // --- Cleaning ---
    CHECK(clean_category_name("  Travel \t") == "Travel");
    CHECK(clean_category_name("Two  words") == "Two  words");  // inner spaces kept
    CHECK(clean_category_name("   ").empty());
    CHECK(clean_category_name("travel") == "Travel");          // first letter made a capital
    CHECK(clean_category_name("  my games ") == "My games");   // only the first letter changes
    CHECK(clean_category_name("iPhone apps") == "IPhone apps");
    CHECK(clean_category_name("2FA codes") == "2FA codes");    // a digit first stays as it is

    // --- Validation ---
    CHECK(validate_category_name("Travel", categories) == NameProblem::None);
    CHECK(validate_category_name("", categories) == NameProblem::Empty);
    CHECK(validate_category_name("  \t ", categories) == NameProblem::Empty);
    CHECK(validate_category_name(std::string(32, 'a'), categories) == NameProblem::None);
    CHECK(validate_category_name(std::string(33, 'a'), categories) == NameProblem::TooLong);
    // 32 two-byte characters (64 bytes) is still 32 characters: allowed.
    {
        std::string accented;
        for (int i = 0; i < 32; ++i) {
            accented += "\xC3\xA9";  // "é" in UTF-8
        }
        CHECK(validate_category_name(accented, categories) == NameProblem::None);
    }
    CHECK(validate_category_name("Work", categories) == NameProblem::Duplicate);
    CHECK(validate_category_name("  wORK ", categories) == NameProblem::Duplicate);  // case and spaces
    CHECK(validate_category_name("All Items", categories) == NameProblem::Reserved);
    CHECK(validate_category_name("favorites", categories) == NameProblem::Reserved);
    CHECK(validate_category_name("UNCATEGORIZED", categories) == NameProblem::Reserved);
    // Renaming a category to its own name, or changing only its case, is fine.
    CHECK(validate_category_name("Work", categories, 2) == NameProblem::None);
    CHECK(validate_category_name("WORK", categories, 2) == NameProblem::None);
    CHECK(validate_category_name("Finance", categories, 2) == NameProblem::Duplicate);

    // --- Add ---
    {
        auto list = sample_categories();
        const auto id = add_category(list, "  travel  ", "plane");  // saved as "Travel"
        CHECK(id == 6);  // one more than the highest id (5)
        CHECK(list.size() == 4);
        CHECK(list.back().name == "Travel");  // cleaned
        CHECK(list.back().icon == "plane");

        std::vector<Category> empty;
        CHECK(add_category(empty, "First", "folder") == 1);
    }

    // --- Rename ---
    {
        auto list = sample_categories();
        CHECK(rename_category(list, 2, " job ", "code"));  // renamed to "Job"
        CHECK(list[1].name == "Job");
        CHECK(list[1].icon == "code");
        CHECK(!rename_category(list, 99, "Nope", "folder"));  // unknown id: nothing changes
        CHECK(list.size() == 3);
    }

    // --- Delete keeps the entries ---
    {
        auto list = sample_categories();
        std::vector<Entry> entries = {make_entry(1, 2), make_entry(2, 2), make_entry(3, 1), make_entry(4, std::nullopt)};

        CHECK(delete_category(list, entries, 2) == 2);
        CHECK(list.size() == 2);
        CHECK(entries.size() == 4);                 // no entry was removed
        CHECK(!entries[0].category_id.has_value());  // now uncategorized
        CHECK(!entries[1].category_id.has_value());
        CHECK(entries[2].category_id == 1);          // other entries untouched

        CHECK(delete_category(list, entries, 99) == 0);  // unknown id: nothing changes
        CHECK(list.size() == 2);

        // --- Uncategorized count and filter ---
        const auto counts = count_entries(entries);
        CHECK(counts.uncategorized == 3);
        EntryFilter only_uncategorized;
        only_uncategorized.uncategorized_only = true;
        CHECK(matches(entries[0], only_uncategorized));
        CHECK(!matches(entries[2], only_uncategorized));
    }

    // --- Move (reorder) ---
    {
        const auto ids = [](const std::vector<Category>& list) {
            std::vector<std::int64_t> out;
            for (const Category& category : list) {
                out.push_back(category.id);
            }
            return out;
        };
        std::vector<Category> list = {{1, "A", "folder"}, {2, "B", "folder"}, {3, "C", "folder"},
                                      {4, "D", "folder"}, {5, "E", "folder"}};

        CHECK(move_category(list, 2, 3));  // down: B after D
        CHECK((ids(list) == std::vector<std::int64_t>{1, 3, 4, 2, 5}));
        CHECK(move_category(list, 2, 1));  // back up
        CHECK((ids(list) == std::vector<std::int64_t>{1, 2, 3, 4, 5}));
        CHECK(move_category(list, 5, 0));  // to first
        CHECK((ids(list) == std::vector<std::int64_t>{5, 1, 2, 3, 4}));
        CHECK(move_category(list, 5, 4));  // to last
        CHECK((ids(list) == std::vector<std::int64_t>{1, 2, 3, 4, 5}));
        CHECK(move_category(list, 1, 99));  // past the end means last
        CHECK((ids(list) == std::vector<std::int64_t>{2, 3, 4, 5, 1}));
        CHECK(move_category(list, 3, 1));  // same position: nothing changes
        CHECK((ids(list) == std::vector<std::int64_t>{2, 3, 4, 5, 1}));
        CHECK(!move_category(list, 42, 0));  // unknown id: nothing changes
        CHECK((ids(list) == std::vector<std::int64_t>{2, 3, 4, 5, 1}));
        CHECK(list[4].name == "A");  // names and icons travel with their category

        // Entries keep their category: they refer to it by id, not position.
        std::vector<Entry> entries = {make_entry(1, 2), make_entry(2, 5)};
        CHECK(move_category(list, 2, 4));
        CHECK(entries[0].category_id == 2);
        CHECK(entries[1].category_id == 5);
    }

    return vault::test::result();
}
