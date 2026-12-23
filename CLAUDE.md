# VAULT

Local-first Windows password manager in C++17.
Planned stack: Qt 6 Widgets, SQLite, libsodium (Argon2id + XChaCha20-Poly1305).
Current state: L3 languages (Settings → General → Application language: English, French, Spanish, German, Portuguese (Brazil) or Follow Windows, on the next start; all UI text through `Text::tr`, `translations/vault_*.ts`) + I1 installer and uninstaller + S2 search everywhere (Ctrl+K finds settings, pages, actions, security lists and tags as well as credentials; a found setting glows) + D1 credential details (Security tab: strength, reuse, age, website, what to do; Activity tab: a timeline of changes and uses, never values, and the last 5 previous passwords, all encrypted in the vault, Clear history; Keep previous passwords in Settings) + M17 polish (Dark / Light / Follow Windows theme, switched instantly; Animations Follow Windows / On / Off; Start with Windows, the tray, close to tray and notifications, kept in `preferences.txt` outside the vault; the score is 100 only when nothing needs a look) + B2 export & import (Import Data: CSV from Chrome, Firefox, Bitwarden, 1Password, LastPass, KeePass(XC), Proton Pass or any similar file, with a preview, duplicates skipped, folders as categories, Undo; Export Vault: an unencrypted CSV after the master password and an "I understand" switch) + B1 backup & restore (Backup Vault to a still-encrypted copy; Restore from Settings, Unlock or Setup, checked on a copy, the replaced vault kept as a safety copy; Manage Backups: the backups made, Switch back / Undo; a Backup check in the Security Center) + W3 item banners (a banner across the top of the detail card: the site's own preview picture, downloaded with its logo and kept encrypted, darkened behind the title; otherwise the logo's colours with a pattern of small logo copies) + W2 website icons (each site's own logo, fetched only from that site over https when "Show website icons" is on, kept encrypted in the vault, checked daily for a new logo) + M16 real unlock (a real encrypted vault in `%LOCALAPPDATA%\VAULT\vault.db`: Setup creates it, Unlock opens it with a growing wait after wrong passwords, every change is saved at once, passwords are decrypted only on reveal/copy/edit, lock wipes the key, Change master password in Settings) + R5 Security Center (score gauge, five checks incl. data integrity, overview chart, recommendations with Review via is:weak / is:fair / is:reused / is:old, Fix Top Issue, updates at once; tooltips everywhere, switchable in Settings → General) + R6 recovery key (a code shown once opens the vault if the master password is forgotten; set up, replace or remove it with the master password) + X1 multi-select (move, favourite or delete several at once) + R4 dashboard (Vault Health score, Quick Actions, Insights) and Security page (weak, reused, old passwords, checked locally one at a time) + Redesign R2 + L1 + C1 + C2 + R3 + L2 + C3 + M8 + W1 + S1 + F1 + M9 + M11 generator + E1 editor + M10 strength scoring + M13 first-run setup + M14 storage layer + M15 crypto (Argon2id-wrapped vault key, XChaCha20-Poly1305 blobs bound to record id and slot, protected key memory) + M12 settings and auto-lock (Settings page, idle auto-lock with a warning, Lock with Windows and on minimize, clipboard and reveal times, privacy switches, generator defaults, shortcuts list, Reset; pattern-aware score and hint in the editor; password generator page and the editor's 🎲, EFF word list; editor: live preview, password basics, username suggestions; search: ranked, typo-tolerant, Ctrl+K palette; Gmail-style filter chips and a Search options form; add, edit and delete items with a countdown and Undo, tags with suggestions; welcome panel when nothing is chosen; safer category deletion; glass panels over a lit background, banner; floating sidebar card: favorites, user-managed and reorderable categories with counts, status card;
list + detail with tabs, sort, filter, row cards, field cards and rearrangeable items ("My order");
M7 features). Roadmap: `docs/roadmap.md`.
Dependencies: Qt 6 (Widgets, Svg, Network, LinguistTools), libsodium, SQLite; Inno Setup 6 (a build tool, for the installer only); build tools from MSYS2 for translations: qt6-tools (lupdate, lrelease, Qt Linguist), qt6-declarative (lupdate needs it), qt6-translations (Qt's own button texts); Lucide icons 1.92.0 (ISC) in `resources/icons/`;
fonts Inter 4.1 + JetBrains Mono 2.304 (SIL OFL 1.1) in `resources/fonts/`. EFF Large and Short Wordlists (CC BY 3.0) and SecLists top 10k common passwords (MIT) in `resources/wordlists/`.

## Environment
- Windows 11, MSYS2 UCRT64 toolchain: g++, CMake, Ninja (in `C:\msys64\ucrt64\bin`).
- Commands run from PowerShell. `C:\msys64\ucrt64\bin` must be on PATH, or `vault.exe`
  fails to start (missing `libstdc++-6.dll`).

## Build
- Configure: `cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug`
- Build: `cmake --build build`
- Run: `.\build\vault.exe`
- Test: `ctest --test-dir build --output-on-failure`
- Package (I1): `powershell -ExecutionPolicy Bypass -File packaging\package.ps1` makes a Release build in
  `build\release`, gathers it in `build\package\VAULT` and the installer `build\installer\VAULT-Setup-<version>.exe`
  (needs Inno Setup 6; `-NoInstaller` for the folder only). The version is `project(Vault VERSION ...)`.
- All build output goes in `build/`, which is git-ignored. Never commit build artifacts.

## How to work with me
- I'm a CS student learning C++ and Claude Code. Explain unfamiliar concepts before using them.
- Work in small milestones; finish and verify one before starting the next.
- Plan before editing multi-file changes; show the plan and wait for approval.
- Never add a dependency (library, CMake package, submodule) without asking first.
- Each milestone is done on its own branch from `main` (e.g. `m4-core-library`); I merge it myself.
- Never commit or push unless I ask.
- Don't run build commands unless I ask; give me the exact commands and I'll run them.

## Security rules
- Never store the master password or credential passwords in plaintext, in memory
  longer than needed, on disk, or in the database.
  The one exception is Export (B2): on an explicit request (master password typed, and an
  "I understand" switch on) VAULT writes the passwords unencrypted to a CSV file the person picks,
  for moving to another password manager. Nothing else may write a password to disk unencrypted.
- Never invent or hand-roll cryptography. Use libsodium only:
  Argon2id for key derivation, XChaCha20-Poly1305 for encryption.
- Never log, print or include secrets in error messages (passwords, keys, plaintext entries).
- SQL must use parameterized queries (`sqlite3_bind_*`). Never build SQL by string concatenation.
- Test data must be synthetic. Never use real passwords or real credentials.

## UI design
- Layout: the images in `docs/design/reference/` are the target design; the layout there is the one
  VAULT uses. Look at them (start with `vault-main.png`) before any UI/UX change and match them closely.
- Colour palette: `docs/design/palette.md` is the source of truth. Read it before any UI/UX change.
- Use only palette colours, by their palette names; no other hex values in `src/ui/` (outside
  `palette.h` and `palette.cpp`, which hold the dark and light sets).
- Text: every word people see goes through `Text::tr("...")` (`ui/text.h`); counts use plural forms
  (`Text::tr("%n item(s)", nullptr, n)`), core sentences are marked with `QT_TRANSLATE_NOOP("Text", ...)`.
  After changing text: `cmake --build build --target update_translations`, then translate the new text in
  every `translations/vault_*.ts` (the `translations_complete` test fails until done).
- Typography and component style: `docs/design/typography.md` (Inter + JetBrains Mono, the type scale).
  Use its levels by name (`@size-*`, `@weight-*` from `typography.h`); no font sizes written in `src/ui/`.
- Motion: `docs/design/motion.md`. Whenever a UI change could be animated, suggest an animation (see
  its ideas list) and ask before adding it; durations and easing come from `motion.h`, never hard-coded.

## Code conventions
- C++17, no compiler extensions (`CMAKE_CXX_EXTENSIONS OFF`).
- Code must compile cleanly with `-Wall -Wextra -Wpedantic`.
- `src/core/` (library `vault_core`): plain C++17, no Qt. Only code that includes `sodium.h`/`sqlite3.h`.
- `src/ui/`: Qt Widgets. Logic goes in core with tests in `tests/` (`CHECK` macro); widgets only display it.
