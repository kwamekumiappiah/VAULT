# VAULT search design

Decided in S1 (before M14 storage, as the roadmap asks). M14's schema follows this.

## What is searched
In this order of importance (a match in an earlier field ranks higher):
1. Title
2. Description
3. Website
4. Username
5. Tags, then category name
6. Notes

**The password is never searched**, and never shown in results.

Within one field, a better match ranks higher: the whole field, its start, the start of a word
(including a capital inside a word: "hub" in "GitHub"), initials ("db" = "Demo Bank"), anywhere
(2+ letters), then a near miss (1 typo in words of 4+ letters, 2 in words of 8+). Several words
must all match, each anywhere. Capitals and accents are ignored ("cafe" finds "Café").
Equal matches keep the list's chosen sort order.

Filters can be typed with words: `tag:` `cat:` (or `category:`) `site:` `is:fav` `no:password`
`no:website` `no:category`.

The rules live in `src/core/search.*` with tests in `tests/test_search.cpp`.

## Where it runs
In memory, on the unlocked vault only. Nothing is indexed on disk. From M16, the searchable
fields are decrypted once at unlock (the list and details need them anyway); searching never
decrypts anything extra and never touches the database. Locking clears everything.

## What the database stores (decided before M14, built in M14)
Nothing a person typed can be read from the vault file without the key. The database only sees
what it needs to find a row and to start unlocking.

| Stored in plain form | Why it's safe |
|---|---|
| Record ids: 16 random bytes each (`randombytes_buf`), never a counter | Say nothing about content, order, age or count; tables are `WITHOUT ROWID`, so there is no hidden counter either |
| The size of each blob, in 256-byte steps (padding) | Only "about how big", never the exact length of a title or a password |
| The header: format version, Argon2id settings and salt, the wrapped vault key (M15) | Needed before anything can be decrypted; useless without the master password |

| Encrypted (XChaCha20-Poly1305, from M16) | Decrypted |
|---|---|
| A credential's **details**: title, description, website, username, notes, tags, category link, favourite flag, created/updated/last used times, "My order" position | Once at unlock, for the list, details and search |
| A credential's **password**, in its **own** blob (`secrets` table) | Only when you reveal, copy or edit that one password, then wiped |
| Categories (name, icon, sidebar position), settings, saved generator presets | At unlock |
| Each record's **kind** (credential, category, settings, preset) | At unlock; it is inside the body, so the file doesn't even say how many credentials it holds |

The tables (`src/core/storage.*`): `header` (one row), `records (id, body)` and
`secrets (record_id, body)`, nothing else. Bodies use VAULT's own record format
(`src/core/record_format.*`): a version byte, the kind, then tagged fields; the parser treats
every body as hostile.

- **Passwords are never decrypted for the list or for search.** Keeping each password apart from
  its details is what lets search work on everything else without touching a single password.
- Timestamps, the favourite flag and the order are encrypted too: plain columns would show when
  each item was made or used and which ones matter most.
- **No search index is written to disk.** A plain-text index would give back what encryption
  hides.
- **Padding:** every body is padded (`sodium_pad`) to a multiple of 256 bytes before it is
  stored (and, from M16, encrypted). Every password up to ~240 bytes gives the same 256-byte
  blob; most items' details fit in one or two blocks.
- SQLite runs with `secure_delete` (deleted rows are overwritten in the file, not just marked
  free), `temp_store=MEMORY` (no temporary files), `journal_mode=DELETE` (no WAL file keeping
  old pages) and `foreign_keys` (deleting an item deletes its password). Every SQL statement is a
  fixed string; values go in only through `sqlite3_bind_*`. A file that isn't a VAULT file, or is
  from a newer VAULT, is refused.
- M14 builds all of this but stores the bodies unencrypted (tests and synthetic data only; VAULT
  itself still runs on the in-memory demo data).

### Plans for M15/M16
- **Two-level key.** Argon2id turns the master password (and the salt) into a key-encryption
  key; that key unwraps a random 256-bit **vault key**, and the vault key encrypts the data. A
  wrong password simply fails to unwrap (the authentication tag doesn't match), so **no password
  hash is stored**. Changing the master password only re-wraps the vault key.
- **Every ciphertext is bound to its place.** The record id and the blob kind (details or
  password) are the AEAD's associated data, so a blob copied to another row, or a password blob
  swapped into a details slot, fails to decrypt instead of being misread.
- **Keys in protected memory.** The vault key and derived keys live in `sodium_malloc` memory
  (guard pages, `mlock`: never swapped to disk) and are wiped (`sodium_memzero`) on lock.
- **Wrong unlock attempts** get a growing delay.


## What results show
- The matched letters of the title and the row's second line are highlighted.
- A match in a field the row doesn't show says where it was found: "Found in description",
  "in tags", "in category" or **"Found in notes"**.
- **Note text is never shown in results**, only "Found in notes". Opening the item shows the
  notes on purpose; search results can list many items at once, and the Ctrl+K palette appears
  over everything, so with screen sharing or someone behind you a search would otherwise show
  pieces of several notes you never meant to open.

## Search history
The last few searches are kept **in memory only**, never written to disk, and wiped on lock:
searches can themselves contain sensitive words.

## Choosing where to search (S1 step 4; since F1 the "Search in" chip)
- The **Search in ▾** chip (F1) offers Title, Description, Website, Username, Tags, Category,
  Notes; none ticked = every field. Typed `in:title`, `in:notes`, ... do the same (also in the
  Ctrl+K palette). There is no Password chip: the password is never searched.
- With fields chosen, the results are split into sections ("In title", "In notes", ...), most
  important field first, each best match first. An item is listed in **every** section of a
  field it was found in, so a match in the notes is never hidden behind a better one.
- In All fields mode a row says every field it was found in that it doesn't show, e.g.
  "Found in description, notes". Still only *where*, never the text found there.
- They reset when the search is cleared and on lock. Grouped results can't
  be rearranged (an item may be listed twice).

## Filters (F1, Gmail-style)
- **The search text is the only place filters live.** The chips under the search box
  (Category, Tags, Favorites, Missing, Updated, Search in) and the **Search options** form (the
  sliders button in the box) only read it and write it, through the core's `set_filter`,
  `set_switch` and `without_filters`. So what filters the list is always visible and editable as
  text, and the chips, the form and the box can never disagree.
- The language: `tag:a,b` / `cat:a,b` (comma = either; separate filters = both), quoted values
  (`tag:"road trip"`), `site:`, `user:`, `is:fav`, `no:password|website|category`,
  `updated:7d|30d|>1y` (measured from "now", which the app passes in), `in:<field>`, `-word`
  (a clear match in a searched field drops the item; a near miss doesn't). An unknown or empty
  value stays an ordinary word.
- **Ranking:** the most matches first (each search word, each ticked tag it has, a ticked
  category), then the best field the words were found in, then the chosen sort.
- Nothing here changes what is searched: never the password; notes are searched but their text
  is never shown. The form's fields and the chips reset on lock, like the search box.
