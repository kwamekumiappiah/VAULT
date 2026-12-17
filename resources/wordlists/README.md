# Word lists

Both by the Electronic Frontier Foundation, from https://www.eff.org/dice (downloaded once, unchanged):

- `eff_large_wordlist.txt`: the EFF Large Wordlist (7,776 words, 3 to 9 letters).
  SHA-256: addd35536511597a02fa0a9ff1e5284677b8883b83e986e43f15a3db996b903e
- `eff_short_wordlist_1.txt`: the EFF Short Wordlist 1 (1,296 shorter words, 3 to 5 letters).
  SHA-256: 8f5ca830b8bffb6fe39c9736c024a00a6a6411adb3f83a9be8bfeeb6e067ae69

Licence: Creative Commons Attribution 3.0 United States (CC BY 3.0 US),
https://creativecommons.org/licenses/by/3.0/us/ . VAULT uses them for the "Memorable" preset of the
password generator. Words that aren't plain letters (e.g. "yo-yo") are skipped when the list is read.

## Common passwords

- `common_passwords_10k.txt`: the 10,000 most common passwords (10,001 lines), from SecLists
  release 2026.2, `Passwords/Common-Credentials/10k-most-common.txt`
  (https://github.com/danielmiessler/SecLists), downloaded once, unchanged.
  SHA-256: 68782d6a4a19a4768d5f15dd66bd534e7a33055cc755411e33f16d18c50fdcce

Licence: MIT, Copyright (c) 2018 Daniel Miessler; full text in `LICENSE-SecLists.txt`. VAULT uses it
only to warn that a typed password is a common one (the strength check, M10). It is read inside the
app; nothing is sent anywhere.
