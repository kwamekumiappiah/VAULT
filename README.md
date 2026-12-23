# VAULT

A local-first password manager for Windows, written in C++17 with Qt 6.

Your vault lives in one encrypted file on your own PC. VAULT never sends it anywhere: there is no account,
no cloud and no sync. The only time it goes online is to fetch a website's own icon, and you can turn that off.

> VAULT is a student project, built to learn C++. Its cryptography comes from libsodium and has not been
> audited. Keep a backup, and use it at your own risk.

## Features

- **Encrypted vault.** Argon2id derives a key from your master password. Every record is encrypted with
  XChaCha20-Poly1305 and tied to its record and field. Passwords are decrypted only when you reveal, copy
  or edit them, and locking wipes the key from memory.
- **Credentials.** Add, edit and delete credentials, with Undo. Each has tags, categories you can reorder,
  favourites and your own order. The details card has a banner, the site's icon, a Security tab (strength,
  reuse, age, what to do) and an Activity tab with a timeline and the last previous passwords.
- **Password generator.** Random passwords, or passphrases from the EFF word lists, with a strength score
  that knows common patterns and the 10,000 most common passwords.
- **Security Center.** A health score, five checks, weak, reused and old passwords, and recommendations.
  It updates as you make changes.
- **Search everywhere.** Ctrl+K finds credentials, settings, pages, actions and tags, and tolerates typos.
- **Auto-lock.** VAULT locks after a time idle, with Windows, or when minimized. Copied passwords are
  cleared from the clipboard after a set time.
- **Recovery key.** An optional code, shown once, that opens the vault if you forget the master password.
- **Backup and restore.** Make encrypted copies of the vault and restore them. The vault you replace is
  kept as a safety copy, so a restore can be undone.
- **Import and export.** Import CSV files from Chrome, Firefox, Bitwarden, 1Password, LastPass, KeePass(XC),
  Proton Pass and others, with a preview first. Export writes an *unencrypted* CSV, after asking for your
  master password.
- **Look and feel.** Dark, light or follow Windows, with animations you can turn off. Start with Windows,
  a tray icon and notifications.
- **Languages.** English, French, Spanish, German and Portuguese (Brazil). The installer is translated too.

## Where things are kept

| What | Where |
|---|---|
| The program (installer) | `%LOCALAPPDATA%\Programs\VAULT` |
| Your vault (encrypted) | `%LOCALAPPDATA%\VAULT\vault.db` |
| Theme, language and window preferences (no secrets) | `%LOCALAPPDATA%\VAULT\preferences.txt` |

Uninstalling asks whether to delete your vault too. The answer **No**, which keeps it, is the default.
If you then install again, VAULT opens the vault with your master password.

## Building

VAULT is built with the MSYS2 UCRT64 toolchain on Windows 10 or 11.

1. Install [MSYS2](https://www.msys2.org/), then run this in its UCRT64 shell:

   ```sh
   pacman -S --needed mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,qt6-base,qt6-svg,qt6-tools,qt6-declarative,qt6-translations,libsodium,sqlite}
   ```

2. Add `C:\msys64\ucrt64\bin` to your PATH, then run this in PowerShell from the repository folder:

   ```powershell
   cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
   cmake --build build
   ctest --test-dir build --output-on-failure
   .\build\vault.exe
   ```

3. To make the installer (this needs [Inno Setup 6](https://jrsoftware.org/isinfo.php)):

   ```powershell
   powershell -ExecutionPolicy Bypass -File packaging\package.ps1
   ```

   It writes `build\installer\VAULT-Setup-<version>.exe`. Add `-NoInstaller` to make only the program folder.

All build output goes in `build/`.

## Project layout

| Folder | What is in it |
|---|---|
| `src/core/` | The core library: crypto, storage, search, strength, import and export. Plain C++17, without Qt. |
| `src/ui/` | The Qt Widgets interface. It only displays what the core works out. |
| `tests/` | Tests for the core, run with `ctest`. |
| `translations/` | Translation files (`vault_*.ts`). Open them in Qt Linguist. |
| `packaging/` | The packaging script and the Inno Setup installer script. |
| `docs/` | The roadmap, the design references, the palette, typography and motion. |

## Translating

All text goes through `Text::tr`. After you change text, run `cmake --build build --target update_translations`,
then translate the new entries in each `translations/vault_*.ts`. The `translations_complete` test fails while
anything is left untranslated.

## Third-party components

- [Qt 6](https://www.qt.io/) (LGPL v3)
- [libsodium](https://libsodium.org/) (ISC)
- [SQLite](https://sqlite.org/) (public domain)
- [Lucide](https://lucide.dev/) icons 1.92.0 (ISC): `resources/icons/LICENSE`
- [Inter](https://rsms.me/inter/) 4.1 and [JetBrains Mono](https://www.jetbrains.com/lp/mono/) 2.304
  (SIL Open Font License 1.1): `resources/fonts/*/OFL.txt`
- [EFF word lists](https://www.eff.org/dice) (CC BY 3.0) and the
  [SecLists](https://github.com/danielmiessler/SecLists) top 10,000 common passwords (MIT): `resources/wordlists/`

## License

No license has been chosen yet, so all rights are reserved for now.
