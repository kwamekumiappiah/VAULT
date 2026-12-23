#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/categories.h"
#include "core/entry.h"
#include "core/entry_edit.h"
#include "core/history.h"
#include "core/password_generator.h"
#include "core/secret_bytes.h"
#include "core/settings.h"
#include "core/site_icon.h"

// The record format (M14): how one record (a credential's details, its password, a category, the
// settings, a generator preset) becomes the bytes of a `body` in the database, and back.
//
// This is serialization, not cryptography: M14 stores these bodies as they are; M15/M16 encrypt
// each padded body as a whole, so everything in it (kind, timestamps, favourite, order) is hidden.
//
// Layout of a body (all integers little-endian, i.e. lowest byte first, on every computer):
//
//   offset 0   1 byte    format version (kFormatVersion = 1)
//   offset 1   1 byte    kind (see Kind)
//   offset 2   fields, each:  1 byte tag | 4 bytes length n (unsigned) | n bytes value
//   then       padding (sodium_pad, ISO/IEC 7816-4: one 0x80 byte, then 0x00 bytes) up to the next
//              multiple of kPaddingBlock. There is always at least one padding byte.
//
// Field values:
//   integer  exactly 8 bytes: a signed 64-bit number (two's complement), little-endian
//   bool     exactly 1 byte: 0 or 1 (any other value is refused)
//   text     n bytes of UTF-8 (checked: invalid UTF-8 and the zero character U+0000 are refused),
//            no terminating zero
//   list     (tags) a run of items, each 4 bytes length + that many bytes of UTF-8 text
//   blob     n raw bytes (W2: a site icon's PNG)
//
// Rules a body must keep (the parser refuses anything else; the encoders only write such bodies):
//   - tags appear in strictly increasing order. This makes each record's bytes unique (one value,
//     one encoding) and refuses a repeated tag for free;
//   - every required field is present; optional ones (a credential's category, the default
//     category) are simply left out when empty;
//   - an unknown tag is refused, not skipped. Skipping would let an older VAULT open a newer
//     file, drop the fields it doesn't know, and lose them when it saves. A newer format gets a
//     new version byte instead, which an older VAULT refuses as a whole;
//   - each field has a size cap (below); the whole body is at most kMaxBodySize;
//   - numbers have ranges: positions are never negative, settings and preset numbers lie in
//     [0, kMaxSmallNumber], enum values (a preset's kind, capitalization, placement) must name
//     a real choice.
//
// The tag numbers of each kind are listed in record_format.cpp ("Field tables"). Ids inside a
// body (Entry::id, Category::id, a credential's category, the default category) are the app's own
// numbers, kept so links between records survive a restart; they are not the database's random
// 16-byte record ids, which the database keeps outside the body.
//
// The parser treats every body as hostile (a damaged file, or one someone else wrote): it checks
// each length against the bytes really left, never reads past the end, never allocates more than
// the caps allow, never throws, and answers "no" (std::nullopt / false) to anything malformed.
namespace vault::core::record {

using Bytes = std::vector<unsigned char>;

inline constexpr std::uint8_t kFormatVersion = 1;

// Padding block: every body is a multiple of this many bytes, so the stored size only says
// "about how big", in 256-byte steps, never the exact length of a title or a password.
// 256 because: every password VAULT accepts in practice (up to ~240 bytes) gives the same 256-byte
// password body; most credentials' details fit in one or two blocks, so short and long titles,
// usernames and websites look alike; categories, settings and presets fit in one block each, so
// they can't be told apart by size either. A larger block would hide more of the long notes but
// waste space on every record; a smaller one (e.g. 64) would let sizes reveal far more.
inline constexpr std::size_t kPaddingBlock = 256;

// The largest body (padded) the encoders write or the parser accepts. The biggest legal
// credential is about 13 KB, so this leaves room without allowing absurd sizes.
inline constexpr std::size_t kMaxBodySize = 64 * 1024;

// Size caps in bytes. The app's limits (entry_edit.h, categories.h) count characters; one
// character is at most 4 bytes in UTF-8, hence the factor of 4.
inline constexpr std::size_t kUtf8MaxBytesPerChar = 4;
inline constexpr std::size_t kMaxTitleBytes = kMaxTitleLength * kUtf8MaxBytesPerChar;
inline constexpr std::size_t kMaxSubtitleBytes = kMaxSubtitleLength * kUtf8MaxBytesPerChar;
inline constexpr std::size_t kMaxUsernameBytes = kMaxUsernameLength * kUtf8MaxBytesPerChar;
inline constexpr std::size_t kMaxWebsiteBytes = kMaxWebsiteLength * kUtf8MaxBytesPerChar;
inline constexpr std::size_t kMaxNotesBytes = kMaxNotesLength * kUtf8MaxBytesPerChar;
inline constexpr std::size_t kMaxTagBytes = kMaxTagLength * kUtf8MaxBytesPerChar;
inline constexpr std::size_t kMaxPasswordBytes = kMaxStoredPasswordLength * kUtf8MaxBytesPerChar;
inline constexpr std::size_t kMaxCategoryNameBytes = kMaxCategoryNameLength * kUtf8MaxBytesPerChar;
inline constexpr std::size_t kMaxIconNameBytes = 64;      // Lucide icon names are short ASCII
inline constexpr std::size_t kMaxPresetNameBytes = kMaxPresetNameLength;  // settings.h counts bytes
inline constexpr std::size_t kMaxSymbolsBytes = 256;      // custom symbols, excluded characters, symbol set
inline constexpr std::size_t kMaxSeparatorBytes = kMaxSeparatorLength * kUtf8MaxBytesPerChar;
// Numbers in settings and presets must lie in [0, kMaxSmallNumber]. The real limits are much
// lower (sanitized() and the generator check them); this only keeps hostile values small enough
// that adding or multiplying them can never overflow an int.
inline constexpr std::int64_t kMaxSmallNumber = 100000;

// What a body holds. Stored as the second byte, so a list of mixed bodies can be sorted out
// after reading (kind_of).
enum class Kind : std::uint8_t {
    Credential = 1,       // a credential's details: everything except the password
    Password = 2,         // a credential's password (the `secrets` table)
    Category = 3,
    Settings = 4,
    GeneratorPreset = 5,
    SiteIcon = 6,    // W2: one site's icon (or "this site has none"), see site_icon.h
    SiteBanner = 7,  // W3: one site's banner picture (or "none"), see site_icon.h
    History = 8,     // D1: one credential's activity (core/history.h)
    OldPassword = 9, // D1: about one previous password of a credential; the password itself is
                     //     this record's secret (a Kind::Password body in the secrets table)
};

// D1: a credential's activity, newest first (at most history::kMaxEvents).
struct HistoryRecord {
    std::int64_t credential_id = 0;
    std::vector<history::Event> events;
};

// D1: one previous password of a credential: which, and when it was replaced.
struct OldPasswordRecord {
    std::int64_t credential_id = 0;
    std::int64_t retired_at = 0;
    std::int64_t sequence = 0;  // higher = replaced later (times can tie within a second)
};

// A credential's details and its place in "My order" (0 = top). `entry.password` is never part of
// this record: it has its own body (encode_password) and is left empty by decode_credential.
// `entry.has_password` is (M16): it says whether that password body exists, so nothing has to
// decrypt a password just to know.
struct CredentialRecord {
    Entry entry;
    std::int64_t position = 0;
};

// A category and its place in the sidebar (0 = first).
struct CategoryRecord {
    Category category;
    std::int64_t position = 0;
};

// --- Encoding: each returns the finished, padded body, or nothing if a value is over its cap or
// isn't valid UTF-8 (so VAULT never writes a body it couldn't read back). ---

[[nodiscard]] std::optional<Bytes> encode_credential(const Entry& entry, std::int64_t position);
// The password's body is secret, so it comes back in a SecretBytes that wipes itself. All
// working memory is wiped too.
[[nodiscard]] std::optional<SecretBytes> encode_password(std::string_view password);
[[nodiscard]] std::optional<Bytes> encode_category(const Category& category, std::int64_t position);
// Stores sanitized(settings). Nothing if a number is outside [0, kMaxSmallNumber].
[[nodiscard]] std::optional<Bytes> encode_settings(const Settings& settings);
[[nodiscard]] std::optional<Bytes> encode_generator_preset(const GeneratorPreset& preset);
// Nothing if the host isn't in icon_host()'s form or the PNG isn't one VAULT would keep.
[[nodiscard]] std::optional<Bytes> encode_site_icon(const site_icon::SiteIcon& icon);
// Nothing if the host isn't in icon_host()'s form or the JPEG isn't one VAULT would keep.
[[nodiscard]] std::optional<Bytes> encode_site_banner(const site_icon::SiteBanner& banner);
// D1. Nothing if the id isn't positive, a time is negative, there are too many events or an
// event isn't a real one.
[[nodiscard]] std::optional<Bytes> encode_history(const HistoryRecord& history);
[[nodiscard]] std::optional<Bytes> encode_old_password(const OldPasswordRecord& old_password);

// --- Decoding: nothing (or false) for anything that isn't a well-formed body of that kind. ---

// The kind of a body (after checking its padding and version), without decoding the rest.
[[nodiscard]] std::optional<Kind> kind_of(const Bytes& body);

[[nodiscard]] std::optional<CredentialRecord> decode_credential(const Bytes& body);
// Writes the password into `password` (its old contents are wiped first). On failure `password`
// is left empty. A string rather than SecretBytes because that is what Entry::password is;
// the caller wipes it (wipe_secret) when done.
[[nodiscard]] bool decode_password(const SecretBytes& body, std::string& password);
// The same into a SecretBytes (M16, VaultSession::password_of): the password's UTF-8 bytes, never
// passing through a std::string. `password` is wiped first and left empty on failure.
[[nodiscard]] bool decode_password(const SecretBytes& body, SecretBytes& password);
[[nodiscard]] std::optional<CategoryRecord> decode_category(const Bytes& body);
// Returns sanitized() settings, so values read from disk are always in range.
[[nodiscard]] std::optional<Settings> decode_settings(const Bytes& body);
[[nodiscard]] std::optional<GeneratorPreset> decode_generator_preset(const Bytes& body);
[[nodiscard]] std::optional<site_icon::SiteIcon> decode_site_icon(const Bytes& body);
[[nodiscard]] std::optional<site_icon::SiteBanner> decode_site_banner(const Bytes& body);
[[nodiscard]] std::optional<HistoryRecord> decode_history(const Bytes& body);
[[nodiscard]] std::optional<OldPasswordRecord> decode_old_password(const Bytes& body);

// --- Padding (exposed for tests and for M15, which encrypts the padded body) ---

// Pads `bytes` in place to the next multiple of kPaddingBlock (always adding 1..256 bytes).
// Returns false (and leaves `bytes` unchanged) if the result would exceed kMaxBodySize. For a
// buffer that holds a secret, reserve size() + kPaddingBlock first so it isn't reallocated.
[[nodiscard]] bool pad(Bytes& bytes);
// The length before padding, or nothing if `size` isn't a positive multiple of kPaddingBlock
// (at most kMaxBodySize) or the padding is malformed.
[[nodiscard]] std::optional<std::size_t> unpadded_size(const unsigned char* data, std::size_t size);

// True if `text` is well-formed UTF-8 (no overlong forms, no surrogates, nothing above U+10FFFF).
[[nodiscard]] bool is_valid_utf8(std::string_view text);

}  // namespace vault::core::record
