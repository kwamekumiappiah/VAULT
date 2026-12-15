# VAULT roadmap

The reference for milestone planning. Each milestone gets its own detailed plan before any code is written,
and its own branch from `main` (for example `m4-core-library`).

## Decisions
- **Layout:** 3-pane: sidebar | entry list | detail panel.
- **Entries:** credentials only: title, username, password, URL, notes, optional category.
- **Categories:** user-defined names (defaults: Personal, Work, Finance). The sidebar shows All items, then
  the categories.
- **Features:** password generator, auto-lock + clipboard clear, strength meter, categories.
- **Final look:** follows Windows light/dark, heavily animated. Until the Polish milestone (M17) there's
  one dark theme and no animation.
- **Code split:**
  - `src/core/` builds the `vault_core` static library. It's plain C++17 + libsodium + SQLite, with no Qt,
    and it's tested in `tests/`.
  - `src/ui/` is Qt Widgets. It only displays and calls the core.
- **No new dependencies.** Tests use plain C++ `CHECK` macros run by CTest.

## Code structure
```
src/core/   entry.h, init.*                 (M4)
            password_generator.*            (M9)   libsodium randombytes_uniform
            strength.*                      (M10)  local estimate, score 0..4 + hint
            storage.*                       (M14)  SQLite, prepared statements only
            crypto.*                        (M15)  Argon2id + XChaCha20-Poly1305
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
- **TEMPORARY unlock placeholder (M5–M15):**
  - It's marked `// TEMPORARY: placeholder unlock, no authentication. Removed in M16.`
  - It only checks that the field isn't empty, clears the field immediately, and switches screens.
  - The typed text is never kept beyond the click handler, never stored, logged or printed.
- The M13 setup screen follows the same rules until M16: nothing typed is stored.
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
| 4  | **Core library + tests:** `vault_core` (entry.h, init.*), `tests/check.h`, `test_init`, CTest | App runs as before; `ctest` passes; only core includes sodium.h/sqlite3.h |
| 5  | **App shell:** AppWindow + QStackedWidget: Unlock (TEMPORARY placeholder) and Vault (placeholder); one dark QSS; demo MainWindow removed | Unlock goes to Vault; nothing typed is stored; dark theme applied |
| 6  | **Vault 3-pane** with synthetic entries and default categories; search; read-only detail; Lock with clear-on-lock | Browse, search and filter; Lock leaves no entry data in the widgets |
| 7  | **Toast + clipboard guard**, reveal/copy | Copy, countdown, clipboard clears |
| 8  | **Entry editor + category management** (add/edit/delete, Undo toast) on the in-memory model | Full add/edit/delete on demo data and categories |
| 9  | **Password generator logic** in core + tests | `ctest` passes the generator tests |
| 10 | **Strength scoring logic** in core + tests (hint never contains the input) | `ctest` passes the strength tests |
| 11 | **Generator page + strength meter widgets** (display only) | Generate and copy; the meter updates live |
| 12 | **Settings + idle auto-lock** | Locks after idle; timers can be configured |
| 13 | **First-run setup screen** (UI only, TEMPORARY, nothing stored) | The create-vault flow can be clicked through |
| —  | **Design note (before M14):** `docs/search-design.md`: what's encrypted, what's searchable (never the password), where search runs, and how it avoids decrypting every password | Reviewed and approved |
| 14 | **SQLite storage** in core: schema following the search design, prepared statements only, synthetic data, tests | Tests create, read, update and delete in a temp database; no string-built SQL |
| 15 | **Crypto** in core: Argon2id + XChaCha20-Poly1305, tests (round trip, wrong key fails, tamper fails) | `ctest` passes the crypto tests |
| 16 | **Real unlock:** setup/unlock use crypto + storage; in-memory model replaced; placeholders removed | Real encrypted vault; the wrong password is rejected |
| 17 | **Polish:** animated transitions, Motion helpers, Reduce motion, light/dark following Windows | Full animated UI; Reduce motion turns all animation off |
