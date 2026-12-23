#pragma once

#include <cstddef>
#include <string_view>

#include "core/secret_bytes.h"

// The recovery key (R6): a long random code, shown once, that can open the vault when the master
// password is forgotten.
//
// What it is: 20 random bytes (160 bits) from libsodium, written as 32 characters of base32.
// Base32 means each character stands for 5 bits, taken from an alphabet of 32 symbols. VAULT uses
// Crockford's alphabet, the digits and capital letters without I, L, O and U:
//
//     0123456789ABCDEFGHJKMNPQRSTVWXYZ
//
// so a written-down code has no 0/O or 1/I/L to confuse (U is left out so no accidental words
// appear). On screen it is split into 8 groups of 4: K7QM-3XRT-....
//
// 160 bits is far more than anyone can guess: even at a billion tries a second it would take
// longer than the age of the universe. The vault key is still wrapped under Argon2id(code), the
// same as for the master password, so the file holds nothing new to attack.
//
// Reading a typed code back is forgiving: case, spaces and dashes don't matter, and O is read as
// 0, I and L as 1 (the characters someone copying by hand is most likely to mix up).
//
// The code is a secret: it only ever lives in SecretBytes (wiped when dropped), and it is never
// logged or stored. Only the vault key wrapped under it is stored (vault_session.h).
namespace vault::core::recovery {

inline constexpr std::size_t kCodeBytes = 20;   // 160 random bits
inline constexpr std::size_t kCodeChars = 32;   // kCodeBytes * 8 / 5
inline constexpr std::size_t kGroupSize = 4;
inline constexpr std::size_t kGroupCount = kCodeChars / kGroupSize;              // 8
inline constexpr std::size_t kDisplayChars = kCodeChars + kGroupCount - 1;       // 39, with dashes

// Longest typed text read at all (a pasted code with extra spaces fits easily). Anything longer
// is refused without looking at it.
inline constexpr std::size_t kMaxTypedChars = 256;

// A new code: its 32 canonical characters (ASCII, no dashes) in `out`. False only if libsodium
// isn't initialized (vault::core::initialize()).
[[nodiscard]] bool generate_code(SecretBytes& out);

// The code split into groups for showing or printing: "XXXX-XXXX-...-XXXX" (39 characters).
// `canonical` must be 32 canonical characters; anything else gives an empty result.
[[nodiscard]] SecretBytes format_code(const SecretBytes& canonical);

enum class ParseResult {
    Ok,
    Empty,         // nothing typed (only spaces and dashes)
    TooShort,      // fewer than 32 code characters
    TooLong,       // more than 32
    BadCharacter,  // a character that isn't in the alphabet (U, punctuation, a letter like é)
};

// Reads a typed or pasted code into its 32 canonical characters (`out` wiped first; empty unless
// Ok). Ignores case, spaces, tabs, line breaks and dashes; reads O as 0 and I, L as 1.
[[nodiscard]] ParseResult parse_code(std::string_view typed, SecretBytes& out);

}  // namespace vault::core::recovery
