#pragma once

// Import and export (B2): reading other password managers' CSV files, and the CSV VAULT writes.
//
// Import: read_import() reads the file's text, recognises who wrote it from the column names in
// its first line, and turns each row into an ImportedItem (VAULT's fields, plus the folder it was
// in). Nothing is saved here: VaultSession::import_items() saves what the person accepted.
// Export: export_header() and export_row() build VAULT's CSV, in Chrome's columns (name, url,
// username, password, note) that every manager imports, plus folder, tags and favorite.
//
// Plain C++ with no Qt (tests/test_transfer.cpp). Every password read or written passes through
// std::strings that are wiped (wipe_items, csv::wipe_rows).

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/entry.h"

namespace vault::core::transfer {

inline constexpr std::size_t kMaxImportBytes = 10 * 1024 * 1024;  // 10 MB: far more than any vault
inline constexpr std::size_t kMaxImportRows = 20'000;

enum class Source {
    Vault,        // a file VAULT exported
    Chrome,       // also Edge, Brave, Opera, Vivaldi (the same columns)
    Firefox,
    Bitwarden,
    OnePassword,
    LastPass,
    KeePassXC,
    KeePass,
    ProtonPass,
    Generic,      // recognised only by its column names (name/title, url, username, password, ...)
};
[[nodiscard]] const char* source_name(Source source);  // "Bitwarden", "Chrome or Edge", ...

struct ImportedItem {
    Entry details;             // title, url, username, notes, tags, favorite, dates; id 0
    std::string password;      // empty = none. Wiped by wipe_items.
    std::string folder;        // the other manager's folder/group, cleaned; empty = none
    std::size_t line = 0;      // where it is in the file (for messages)
    bool duplicate = false;    // already in the vault, or earlier in the same file (mark_duplicates)
};

struct ImportProblem {
    std::size_t line = 0;
    std::string reason;  // "the password is longer than 256 characters"; never the value itself
};

enum class ReadError {
    None,
    TooLarge,        // over kMaxImportBytes
    NotText,         // not UTF-8 text (e.g. a spreadsheet saved as .xlsx, a picture)
    BadCsv,          // not readable as CSV (see `line`)
    TooManyRows,
    NoColumns,       // the first line doesn't name a password column and a title/url column
    Empty,           // only the header line
};

struct ImportFile {
    Source source = Source::Generic;
    std::vector<ImportedItem> items;
    std::vector<ImportProblem> problems;  // rows that can't be imported (with the reason)
    std::size_t not_logins = 0;           // cards, identities, ...: VAULT stores logins only
    std::size_t line = 0;                 // BadCsv: where
};

// Reads a whole file's bytes. `now` (seconds since 1970) dates items the file gives no date for.
[[nodiscard]] ReadError read_import(std::string_view file, std::int64_t now, ImportFile& out);

// Marks items already in `existing` (same website and username, or with no website the same
// title and username; upper/lower case ignored), and later copies of an item in the same file.
// Returns how many are marked.
std::size_t mark_duplicates(std::vector<ImportedItem>& items, const std::vector<Entry>& existing);

// Overwrites the passwords (and the other texts) of `items`, then empties it.
void wipe_items(std::vector<ImportedItem>& items);

// --- Export ---

// The first line of VAULT's CSV: name,url,username,password,note,folder,tags,favorite
[[nodiscard]] std::string export_header();
// One credential's line. `password` may be empty (no password). `folder`: its category's name.
// Tags are joined with "; ". The caller wipes the returned string.
[[nodiscard]] std::string export_row(const Entry& entry, std::string_view password, std::string_view folder);

}  // namespace vault::core::transfer
