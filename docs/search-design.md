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
Passwords are never part of this: a credential in memory only has `has_password` (for the
"Missing password" filter, `no:password` and the welcome panel), and each password stays encrypted
until a reveal, copy or edit decrypts that one (VaultSession::password_of).

## What the database stores (decided before M14, built in M14)
Nothing a person typed can be read from the vault file without the key. The database only sees
what it needs to find a row and to start unlocking.

| Stored in plain form | Why it's safe |
|---|---|
| Record ids: 16 random bytes each (`randombytes_buf`), never a counter | Say nothing about content, order, age or count; tables are `WITHOUT ROWID`, so there is no hidden counter either |
| The size of each blob, in 256-byte steps (padding) | Only "about how big", never the exact length of a title or a password |
| The header: format version, Argon2id settings and salt, the wrapped vault key (M15) | Needed before anything can be decrypted; useless without the master password |
| The recovery row, if one is set up (R6): its own Argon2id settings and salt, the vault key wrapped a second time | Useless without the recovery code (160 random bits) |

| Encrypted (XChaCha20-Poly1305, from M16) | Decrypted |
|---|---|
| A credential's **details**: title, description, website, username, notes, tags, category link, favourite flag, created/updated/last used times, "My order" position | Once at unlock, for the list, details and search |
| A credential's **password**, in its **own** blob (`secrets` table) | Only when you reveal, copy or edit that one password, then wiped |
| Categories (name, icon, sidebar position), settings, saved generator presets | At unlock |
| Each record's **kind** (credential, category, settings, preset) | At unlock; it is inside the body, so the file doesn't even say how many credentials it holds |

The tables (`src/core/storage.*`): `header` (one row), `records (id, body)`,
`secrets (record_id, body)` and, from layout version 2 (R6), `recovery` (at most one row),
nothing else. A version-1 file gets the empty `recovery` table when it is first opened. Bodies use VAULT's own record format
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

### Encryption (built in M15, used by the app from M16)
The code is `src/core/crypto.*` (no SQLite) and `src/core/vault_file.*` (puts its results into
the tables). libsodium only; nothing home-made.

- **Two-level key.** Argon2id (`crypto_pwhash`, `ALG_ARGON2ID13`) turns the master password and
  a random 16-byte salt into a 32-byte key-encryption key (KEK). The KEK only wraps (encrypts,
  XChaCha20-Poly1305) a random 256-bit **vault key**, and the vault key encrypts the data. The
  KEK is wiped right after wrapping or unwrapping. A wrong password simply fails to unwrap (the
  authentication tag doesn't match), so **no password hash is stored**. Changing the master
  password (`rewrap_vault_key`) draws a new salt and re-wraps the same vault key: no data is
  re-encrypted, only the header changes.
- **Argon2id cost.** New vaults use libsodium's **MODERATE** preset: 3 passes over 256 MiB,
  about **0.33 s** per unlock on the development machine (libsodium 1.0.22). INTERACTIVE
  (64 MiB, ~0.05 s) makes each guess about 6× cheaper for someone who has stolen the file;
  SENSITIVE (1 GiB, ~2 s) is slow and can fail on a laptop short of free RAM. A vault is unlocked
  a few times a day, so a third of a second is the best trade. The settings are stored, so a
  later VAULT can raise them (re-wrap) without breaking old files.
- **Settings read from a file are checked first** (`validate_kdf_params`), before any work:
  algorithm must be Argon2id 1.3; 1–10 passes; 8 KiB–1 GiB memory, in whole KiB (Argon2 counts
  KiB, so 8192 and 8193 bytes would be two header values giving one key). The lower bounds are
  libsodium's minimums; the upper ones stop a damaged or hostile file from making one unlock
  attempt take minutes or gigabytes. Tests use the minimum cost so they stay fast.
- **The master password** is read in place as bytes (UTF-8), never copied by the crypto code;
  the caller wipes its buffer straight after. An empty one is refused (the setup screen requires
  12+ characters), and so is one over 4096 bytes.
- **Wrapped key** (`header.wrapped_key`), exactly 73 bytes:
  `version (1) | nonce (24) | encrypted vault key (32) | tag (16)`.
  Its associated data (covered by the tag, not stored) is
  `"VAULTKEY" | wrap version (1) | algorithm (8) | ops limit (8) | mem limit (8) | salt (16)`,
  integers little-endian. So any change to the KDF settings or salt in the file makes unlocking
  fail, even where the derived key would come out the same. A wrong password, a changed byte,
  and a wrapped key of the wrong size or version all give the same error,
  `WrongPasswordOrDamaged`: VAULT never tells which.
- **Every ciphertext is bound to its place.** Each padded body is encrypted on its own with the
  vault key and a fresh random 24-byte nonce (XChaCha20's long nonce makes random nonces safe; no
  counter that a restored backup could rewind). Stored blob:
  `version (1) | nonce (24) | encrypted padded body | tag (16)` (41 bytes over the body).
  Associated data: `"VAULTREC" | blob version (1) | slot (1) | record id (16)`, where slot 1 is
  `records.body` (details, categories, settings, presets) and 2 is `secrets.body` (a password).
  A blob copied to another row, or a password blob swapped into a details slot, fails to decrypt
  instead of being misread. The two prefixes keep the wrapped key and record blobs apart.
- **Keys in protected memory** (`SecureKey`). The vault key and the KEK live in `sodium_malloc`
  memory (guard pages; locked in RAM, never in the page file), set to no-access while idle and
  read-only only inside a scoped `SecureKey::Access`; `wipe()` and the destructor free it with
  `sodium_free`, which zeroes it. Not copyable, movable. A decrypted password goes into a
  self-wiping `SecretBytes`.
- Still for M16: wiring setup/unlock to this, wiping the in-memory model on lock, and a
  **growing delay** after wrong unlock attempts.

### Recovery key (R6)
`src/core/recovery_code.*` makes the code; `VaultSession` stores and uses it.

- **The code:** 20 random bytes (`randombytes_buf`, 160 bits), written as 32 characters of
  Crockford base32 (`0-9 A-Z` without `I L O U`) in 8 groups of 4. Typing it back ignores case,
  spaces and dashes, and reads O as 0 and I/L as 1. It is shown once and only ever held in
  `SecretBytes`; it is never stored.
- **A second wrap of the same vault key.** Argon2id(code, its own salt) gives a KEK that wraps
  the vault key exactly like the master password's (73 bytes, same layout), stored in the
  `recovery` table. Its associated data starts with `"VAULTRCV"` instead of `"VAULTKEY"`, so a
  master wrap can never be used as a recovery wrap or the other way round, even with the same
  secret. Nothing is re-encrypted to set one up, replace it or remove it.
- **Setting one up needs the master password**, so someone at an unlocked PC can't quietly add
  a second way in. Replacing it makes the old code useless at once; removing it deletes the row.
- **Recovering:** the code opens the vault, then the vault key is wrapped under the new master
  password and that header is saved in one transaction. The old password stops working; the
  recovery key keeps working (and changing the master password never touches it). Wrong codes
  get the same growing wait as wrong passwords.
- A damaged recovery row never blocks the master password: it then counts as "no recovery key".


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
