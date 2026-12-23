# VAULT roadmap

The reference for milestone planning. Each milestone gets its own detailed plan before any code is written,
and its own branch from `main` (for example `m4-core-library`).

## Decisions
- **Layout:** the design in `docs/design/reference/vault-main.png`: a custom frameless top bar, then
  sidebar | "My Vault" header over list + detail | dashboard column (Vault Health, Quick Actions, Insights).
  Colours come only from `docs/design/palette.md`. (Replaces the earlier 3-pane layout; redesign R1–R4.)
- **Redesign decisions (2026-12-16):**
  - Favorites are back (star on rows and detail, sidebar item and list tab).
  - Custom title bar, Lucide SVG icons, Segoe UI Variable font.
  - Panels for features not built yet are shown in place but clearly disabled, with no fake numbers.
  - The list scrolls with "Showing N items" (no pagination).
  - The sparkle, bell and avatar from the image are left out.
  - Entries show monogram tiles, never brand logos.
  - The greeting doesn't contain a real name, and demo data stays synthetic.
  - The banner is an owner-supplied image (`resources/images/banner.png`).
  - Two searches, as in the design: the list search (Ctrl+F) filters the current list; the top-bar
    search (Ctrl+K) searches the whole vault. Once pages and actions exist (M8+), the top search becomes
    a quick-jump with a drop-down of entries, pages and actions.
- **Entries:** credentials only: title, username, password, URL, notes, optional category; from R2 also
  favorite, subtitle, tags, created/updated times.
- **Categories:** user-defined names, each with a Lucide icon (defaults, from the design: Personal, Work,
  Gaming, Finance, Others). The sidebar shows All Credentials, Favorites, then the categories. A row's category
  chip (R3) always shows the entry's real category, so the sidebar and the list agree.
- **Features:** password generator, auto-lock + clipboard clear, strength meter, categories.
- **Final look:** follows Windows light/dark, heavily animated. Animations are added as each part is
  built (`docs/design/motion.md`); the light theme and Reduce motion come in the Polish milestone (M17).
- **Code split:**
  - `src/core/` builds the `vault_core` static library. It's plain C++17 + libsodium + SQLite, with no Qt,
    and it's tested in `tests/`.
  - `src/ui/` is Qt Widgets. It only displays and calls the core.
- **Dependencies:** Qt 6 (Widgets, Svg), libsodium, SQLite, and Lucide icons 1.92.0 (ISC/MIT, only the
  icons used, in `resources/icons/` with `LICENSE`); fonts Inter 4.1 and JetBrains Mono 2.304 (SIL OFL 1.1,
  in `resources/fonts/` with `OFL.txt`; see `docs/design/typography.md`). Nothing else without asking. Tests use plain C++
  `CHECK` macros run by CTest.

## Code structure
```
src/core/   entry.h, init.*                 (M4)
            password_generator.*            (M9)   libsodium randombytes_uniform
            strength.*                      (M10)  local estimate, score 0..4 + hint
            storage.*                       (M14)  SQLite, prepared statements only
            record_format.*, secret_bytes.* (M14)  record bodies, padding, self-wiping buffer
            crypto.*                        (M15)  Argon2id + XChaCha20-Poly1305, SecureKey
            vault_file.*                    (M15)  crypto + storage: encrypted header, records, secrets
src/ui/     app_window.*, theme.*, screens/*, widgets/*, entry_list_model.*
tests/      check.h, test_*.cpp (one executable per area, registered with add_test)
docs/       roadmap.md, search-design.md (before M14)
```

## Screens (the milestone that builds each part is in brackets)
1. **First-run setup** [M13]: master password + confirm, live strength meter, "no recovery" warning, and a
   Create button that's disabled until the password is strong enough and both fields match.
2. **Unlock** [placeholder M5, real M16]: password field with show/hide, a Caps Lock warning, and an Unlock
   button. Once it's real, repeated failures add an increasing delay.
3. **Vault 3-pane** [M6]:
   - **Sidebar:** All items, then categories, then Generator, Settings and Lock. Entries in a deleted
     category stay in the vault without a category.
   - **List:** coloured initial, title and subtitle for each entry, live search, an empty state, and
     keyboard navigation (arrow keys, Ctrl+F for search).
   - **Detail panel:** the selected entry's fields, with copy buttons and a password reveal button.
4. **Toast bar** [M7]: "Copied", "Saved", "Deleted - Undo", and the clipboard-clear countdown.
5. **Entry editor** [M8]: in the detail panel: title, username, password, URL, notes and category. It has
   a strength meter (M11), Generate, and a prompt if you leave with unsaved changes.
6. **Generator page** [M11]: preview, length slider (8–64), character-set toggles, "avoid look-alike
   characters", plus Copy and "Use this".
7. **Settings** [M12]: auto-lock time, clipboard-clear time. Theme and Reduce motion are added in M17.

## UI security rules
- **Master password (M16):** taken from the box once (normalized to Unicode NFC, as UTF-8), the box is
  cleared at once, the bytes are used for Argon2id and wiped. It is never stored, logged or printed; a
  wrong one is only "not the master password", with a growing wait (1, 2, 4… 30 s) after each.
  (M5–M15 had a TEMPORARY placeholder Unlock that checked nothing.)
- **Passwords stay encrypted** in the vault file; the screens' list holds only "has a password". One is
  decrypted only for reveal, copy or edit, and wiped right after.
- The generator uses only libsodium's `randombytes_uniform`. Strength scoring is local only, and the hint
  never repeats the password.
- Password fields use `QLineEdit::Password`. Revealing a password is temporary and only when the user asks.
- Clipboard clear only wipes the clipboard if it still holds what VAULT copied.
- **Locking clears the vault, it doesn't just cover it.** Lock and auto-lock switch to the Unlock screen
  *and*:
  - empty the entry list model
  - clear every detail and editor widget
  - clear the search box
  - cancel any pending reveal.
  
  From M16 the in-memory entries are also wiped (`sodium_memzero` where it applies).
- Until M14, all entries are synthetic in-memory demo data (`demo_user`, `test@example.com`, ...).

## Milestones
| #  | Milestone | Done when |
|----|-----------|-----------|
| 1–3 | CMake skeleton; Qt 6, libsodium and SQLite linked; TEMPORARY signals/slots demo window | Done |
| 4  | **Core library + tests:** `vault_core` (entry.h, init.*), `tests/check.h`, `test_init`, CTest | Done |
| 5  | **App shell:** AppWindow + QStackedWidget: Unlock (TEMPORARY placeholder) and Vault (placeholder); one dark QSS; demo MainWindow removed | Done |
| 6  | **Vault 3-pane** with synthetic entries and default categories; search; read-only detail; Lock with clear-on-lock | Done |
| 7  | **Toast + clipboard guard**, reveal/copy | Done |
| R1 | **Redesign foundation:** palette in code (`palette.h` + `@name` stylesheet template, tested), Lucide icons via Qt SVG + resources, frameless window with custom title bar (Ctrl+K search), layout skeleton (sidebar, header, list/detail cards, dashboard column), restyled unlock card | New look; all M6/M7 features still work |
| R2 | **Sidebar + core data + category management:** create/rename/delete categories (core rules + tests; deleting keeps entries as Uncategorized); in-memory vault kept while VAULT runs; favorite/subtitle/tags/timestamps in `Entry`, favorites filter, counts, URL→domain (tests); ~28 demo entries; sidebar nav with icons, counts, collapsible categories, status card, Lock Vault (Ctrl+L) | Sidebar matches the design |
| C1 | **Reorder categories:** drag and drop in the sidebar (drop line, auto-scroll), Move up/down in the ⋯ menu, Alt+Up/Down; `core::move_category` + tests. Order kept in memory until M14 | Categories can be rearranged by mouse and keyboard |
| C2 | **Category dialog upgrade:** group chips, 5-row grid, ✕, stronger chosen icon, sidebar-row preview with count; animations: dialogs dim the window behind and fade/rise in, fade out (`VaultDialog`), pages slide, icon pop + preview icon breaks apart and rebuilds, name problem fades in, Enter on a bad name shakes | Both dialogs match the look; every animation respects `motion::enabled()` |
| R3 | **List + detail:** tabs (All/Favorites/Recent = recently used), sort menu, filter menu (tags, without category), row cards (monogram, chip, star, ⋯ menu), "Showing N of M"; detail header card (star works, edit/duplicate/delete wait for M8), Details/Security/Activity/Notes tabs, field cards (open website: http/https only), tags, timestamps; core: `entry_list` (arrange, tab counts, tags, favourites, last used, monogram colour) + tests; rearranging ("My order" sort; drag with drop line and auto-scroll, Alt+↑/↓, Move up/down/to top/to bottom; not in Recent); animations: list and detail cross-fade, sliding tab pill and underline, star pop, rows slide when an item moves. "Last used" and "My order" kept in memory until M14 | List and detail match the design |
| L2 | **Glass, banner and alignment:** see-through glass panels over a lit background (ambient blue light, rim highlights, soft glow around panels); the banner behind the "My Vault" strip (no card; edges fade into the window; supplied by the project's owner, who holds the rights); date and time above the dashboard column; search box 16 px from the top; the sidebar's Vault button, the list, detail and dashboard cards all share one top (`layout_metrics.h`) | Layout lines up with the reference; panels look like glass |
| C3 | **Safer category deletion:** a choice of deleting the category only (items move to Uncategorized) or the category and its items (warning listing them; type a random 10-character code first); Delete starts a red bar that drains (5 s / 10 s) and Cancel or Esc stops it; a toast confirms; core `delete_category_and_entries` + tests; category names need at least one letter or number (symbols and emoji alone are refused) | Nothing is deleted without a deliberate, cancellable step |
| —  | **Security page** (after M10): weak and reused passwords, using the strength scoring. Milestone to be scheduled | Shown disabled in the sidebar until then |
| 8  | **Entry editor** (add/edit/delete entries, Undo toast) on the in-memory model (categories were done in R2). Steps 1-2 done: core `entry_edit` + `text_rules` with tests (checks: title 64 and needs a letter or number, description 45, website http/https with a real host, tags 24 each and 10 per item; add at the top of My order; tag history = tags in use); editor in the detail card (+ button, Ctrl+N, Ctrl+E, double-click, "+ Add tag"; Save/Ctrl+S/Enter, Cancel, Esc asks before discarding changes; live limit messages; category list refreshes; tag suggestion pills); new rows fade in with a glow. Duplicate was dropped. Step 3 done: delete (bin button, row menu, Del) with a 5 s cancellable countdown, then an Undo toast for 8 s (Ctrl+Z too) that puts the item back in its place; the deleted item is kept only for those 8 s and never past a lock; rows close up with a fade and slide. **M8 done.** Multi-select (delete or move several) comes later as its own milestone | Full add/edit/delete of entries on demo data |
| S1 | **Search** (done): ranked search (title > description > website > username > tags > category > notes, never the password), typos, accents, initials, typed filters (tag: cat: site: is:fav no:… in:…), highlights and "Found in …" (never note text), recent searches (memory only), field chips with grouped results, Ctrl+K command palette. See docs/search-design.md | Done |
| F1 | **Filters, Gmail-style** (done): a chips row under the list's search box (Category, Tags, Favorites, Missing, Updated, Search in; dropdowns with counts; Clear all), a Search options form (sliders button), `tag:a,b` either-lists, `-word`, `updated:`, `user:`; the search text holds every filter; more matches rank first | Chips, form and typed text always agree; tests pass |
| 9  | **Password generator logic** in core + tests (done; G3 rules added): every rule is checked by tests, and a password that breaks a shape rule is drawn again so results stay equally likely. Random passwords (4 kinds, exclude similar, avoid ambiguous, website rules: minimums for all four kinds (0-10), allowed symbols, characters never to use, start with a letter, no symbol at the ends, no repeated characters, no identical neighbours, no sequences), PINs (4-12; no digit twice in a row, no easy patterns), EFF word passphrases (Large or Short list, word length range, total length limits, no repeated words, different first letters, six capital styles, any or random separator, 0-4 digits and 0-3 symbols placed at the start, end, between words, attached or spread, padding), saved presets (rules only, in memory until M12), entropy, six strength levels (Weak to Excellent at 100+ bits), crack-time estimate, a 5-minute in-memory history; libsodium randomness only | Done |
| 10 | ✅ **Strength scoring logic** in core + tests (hint never contains the input): `core/strength.*`, patterns (common passwords from SecLists top 10k, EFF words, keyboard runs, sequences, repeats, dates, the credential's own words) and a shortest-path score; the editor shows the level, the main finding and a fixed hint | `ctest` passes the strength tests |
| 11 | **Generator page + strength meter widgets** (display only). Done: the Generator page (docs/design/reference/generator.png: options, presets, analysis, Recent Generations, Save to Vault as a new credential or into an existing one, Ctrl+C/Ctrl+S/Ctrl+R, Ctrl+K action) and the editor's 🎲 popover. Still to do after M10: a live strength meter for passwords you type in the editor | Generate and copy; the meter updates live |
| 12 ✅ | **Settings + idle auto-lock** (page from `docs/design/reference/settings.png`: General, Security & Privacy, Auto-Lock, About; later parts shown disabled with their milestone. Core `settings` + `auto_lock` with tests; status card countdown, warning toast with Stay unlocked, Lock with Windows via `wtsapi32`, count from last use or from unlock, lock when minimized, clipboard clear time, default category, reveal hide time, recent searches and Recent Generations switches, generator defaults (preset, length, words), keyboard shortcuts list, Reset all settings. In memory until M14) | Locks after idle; timers can be configured |
| 13 | ✅ **First-run setup screen** (UI only, TEMPORARY, nothing stored): Create your vault card with live strength, confirm box, requirements from `core/master_password` (12+ characters, at least Strong, both match; tested), a no-recovery warning to acknowledge, Caps Lock note on Setup and Unlock. Shown first on every launch until M16 | The create-vault flow can be clicked through |
| —  | **Design note (before M14):** `docs/search-design.md`: what's encrypted, what's searchable (never the password), where search runs, and how it avoids decrypting every password | Reviewed and approved |
| 14 | ✅ **SQLite storage** in core (no UI yet; the app still runs on demo data). Following `docs/search-design.md` ("What the database stores"): only `header` (format version; M15's Argon2id settings, salt and wrapped key, empty for now), `records (id, body)` and `secrets (record_id, body)`; ids are 16 random bytes, tables STRICT and WITHOUT ROWID. Everything else (kind, fields, timestamps, favourite, "My order" and sidebar positions, category link) is inside the body: `core/record_format` (versioned tag-length-value format, little-endian, hostile-input parser, padded to 256-byte steps with `sodium_pad`) for credential details, passwords, categories, settings and generator presets. `core/storage`: RAII Database/Statement/Transaction, prepared statements only, application id + schema version + exact schema check, `secure_delete`, `temp_store=MEMORY`, `journal_mode=DELETE`, `foreign_keys` (a password goes with its item), all read back. `core/secret_bytes`: self-wiping buffer. Tests: round trips, every truncation, garbage, padding, temp-database create/reopen/update/delete/cascade/rollback, injection text, refused files | Tests create, read, update and delete in a temp database; no string-built SQL |
| 15 | ✅ **Crypto** in core (no UI yet; the app still runs on demo data). `core/crypto`: Argon2id (libsodium MODERATE: 3 passes, 256 MiB, ~0.33 s here) turns the master password + a random 16-byte salt into a key-encryption key that wraps a random 256-bit vault key with XChaCha20-Poly1305; the wrap is bound to the Argon2id settings and salt (associated data), so a wrong password or any edited header byte fails the same way, and no password hash is stored. Settings from a file are bounds-checked before any work. Changing the master password re-wraps the vault key only. Each padded body is encrypted with a fresh random nonce and bound to its record id and slot (details or password), so moved or swapped blobs fail. `SecureKey`: `sodium_malloc` memory, no-access while idle, scoped read access, wiped on destruction. `core/vault_file`: puts it into the M14 tables. Tests: KDF, bounds, wrap/unwrap, every flipped bit, re-wrap, every byte change of a blob, moved/swapped blobs, fuzzing, and an encrypted vault file whose raw bytes contain none of the synthetic data | `ctest` passes the crypto tests |
| 16 | ✅ **Real unlock:** setup/unlock use crypto + storage; in-memory model replaced; placeholders removed. Each padded body encrypted on its own (details decrypted at unlock, a password only on reveal/copy/edit); protected key memory wiped on lock; growing delay after wrong unlock attempts | Real encrypted vault; the wrong password is rejected |
| X1 | ✅ **Select several credentials:** Ctrl+click, Shift+click, Ctrl+A, Esc; selected rows get a tick; the details card shows a selection panel (Move to category, Add to / Remove from Favorites, Delete N with the 5 s bar, Clear); Undo brings all back in place; each action is saved in one transaction (save_credentials / delete_credentials); drag-to-reorder paused while several are chosen. Also: double-click no longer opens the editor; auto-lock default 10 min | Move or delete many at once; all or nothing in the file |
| E1 | **Credential editor upgrade** (done): live preview card with favourite star, fields in the original order (Title first), four basic password checks (score with M10), "you're changing this password" note, website checked as you type, username suggestions, notes limited to 2,000 characters with a counter, unsaved dot, shortcut hints | Editor shows the credential as you type; checks and suggestions work; core tests pass |
| R4 | ✅ **Dashboard + Security page:** Vault Health (ring score = share of passwords Good or better and not reused; checklist: master password strength scored at unlock, XChaCha20 encryption, auto-lock setting, issues), Quick Actions (Add Credential, Generate, Security, Lock Vault; Import/Export come with M17), Insights (weak, reused, old, no password; each opens its Security section); Security page with Open / Change password per credential. Passwords are checked one at a time after unlock (core/vault_audit: strength + keyed BLAKE2b fingerprint, key random per unlock), wiped at once; only levels and fingerprints stay, wiped on lock. New optional `password changed` date in the vault file (older vaults use the created date) | Every card shows real data; no password kept after its check |
| R5 | ✅ **Security Center** (docs/design/reference/security.png): five stat tiles (Vault Health, Total Items, Weak, Reused, Missing Website), Security Score gauge (redrawn with ticks, glow and knob; shared with the dashboard), Security Checks (master password, encryption, auto-lock, uniqueness, data integrity: passwords that fail to decrypt), Quick Actions (Fix Top Issue, Change Master Password, Password Generator, Security Settings), Password Security Overview ring chart (Strong/Fair/Weak/Reused, + No password / Unreadable / Checking when present), Security Recommendations with Review (opens the vault list filtered by new search filters is:weak / is:fair / is:reused / is:old, or no:password / no:website). Updates at once on every change; tooltips explain every check, slice and recommendation, with a Show tooltips switch in Settings → General (saved, optional field). Also: spaced dots in every password box, theme tiles keep their highlight | Matches the reference; every number real |
| R6 | ✅ **Recovery key**: a 32-character code (160 random bits, Crockford base32, 8 groups of 4) shown once; the vault key is wrapped a second time under Argon2id(code) with its own salt, in a new `recovery` table (layout version 2; version-1 files upgrade themselves when opened), associated data `"VAULTRCV"` so the two wraps can't stand in for each other; setting one up needs the master password and is only saved on Done (Cancel, Esc or locking throw it away; when replacing, the old code keeps working until then); removing it needs the master password too; Unlock offers "Forgot master password?" (only when a key exists) → recovery key → new master password, with the same growing wait for wrong codes; Settings → Security & Privacy → Recovery key (Set up / Replace / Remove); Security Center: a sixth Security Checks row and the fourth Quick Action (Set Up / Replace Recovery Key), Security settings moved to a link on the checks card; a damaged recovery row never blocks the master password | Losing the master password is recoverable with the code, and only with it |
| W2 | ✅ **Website icons** (`Qt6::Network`, approved): an item with a website shows the site's own logo, fitted to its square with no tile (all-dark logos such as GitHub's are shown in the light text colour); fetched straight from the site over https (only the domain is sent; no cookies, no log-ins, a plain browser name; never a third-party icon service): `/favicon.ico`, then the home page's `<link rel="icon">` list, largest declared size first, stopping at 96 px or more; redirects only to the same site or its `www.` twin; IP addresses, `localhost` and private names (.local, .lan, ...) never asked; at most 3 sites at a time, 8 s, 128 KB per icon, 256 KB of a page; PNG/ICO/JPEG/GIF by their first bytes (no SVG); redrawn by VAULT as a fresh 128 px PNG and stored encrypted in the vault (a new record kind); checked again once a day (a new logo replaces the old one, a failed check keeps it); a site with no icon asked again after 30 days, an unreachable one when Windows reports a connection; on by default, Settings → Security & Privacy → "Show website icons" (off: letters, saved icons kept, VAULT stays offline); a new icon fades in (`kNormal`) | Icons appear for known sites; with the switch off VAULT never goes online |
| W3 ✅ | **Item banners**: a banner across the whole top of the detail card, behind the logo, title and buttons (no inner card, as in `vault-main.png`), fading out above the tabs. When the site names a preview picture (`og:image` / `twitter:image`) on itself or its `www.`, it is downloaded with the logo (same switch, same rules, at most 1.5 MB, at least 300 px wide), kept encrypted in the vault as a 640×336 JPEG (≤ 60 KB, record kind 7), checked daily (30 days when none), and darkened strongly on the left so the title stands out. Otherwise: a gradient in the logo's main colours (`core::banner::main_colours`) with a pattern of small, sharp logo copies fading towards the left; the letter tile's colour without a logo. Light diagonal streaks on top. Fades in when the logo or picture arrives and cross-fades between items | Every item shows a banner that matches VAULT's style |
| B1 | ✅ **Backup & Restore**: Settings → Backup Vault saves an exact, still-encrypted copy of the vault (SQLite online backup API, written as `.part`, checked with `quick_check`, then renamed) wherever the person picks; it opens with the master password or recovery key the vault had then. Restore Backup (Settings, the Unlock screen, first-run Setup) first reads the file's 100-byte header (`peek_file_kind`: not SQLite / not a VAULT / newer VAULT reported at once), then asks for the backup's password (or its recovery key + a new master password) and, while unlocked, the current master password; it is checked on a copy, the current vault is kept as `vault-before-restore.db`, and a failure puts it back. Manage Backups lists the backups made (kept encrypted in the settings, newest first, at most 20; carried over by a restore), with Restore, Show in folder and Forget, and the safety copy with Switch back (the two files swap, so it works both ways) and Delete; Undo in the "Backup restored" message switches back. Security Center: a seventh check, Backup (amber after 30 days); Settings: "Last backup: …". Also fixed: the Settings page now shows the vault's saved settings (it had kept its defaults and saved them back). Export and Import: B2. |
| 17 | **Polish:** Reduce motion setting, light/dark following Windows, remaining animations from `docs/design/motion.md` (animations are added along the way, using `src/ui/motion.h`) | Reduce motion turns all animation off; light theme works |
