#include "core/record_format.h"

#include <sodium.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>

namespace vault::core::record {

namespace {

// ---------------------------------------------------------------------------------------------
// Field tables
//
// Each kind of body has a table that lists its fields: the tag (1 byte), the type of the value,
// whether it is required, and its limits. The encoder (Writer) and the parser (parse_fields) both
// check values against the *same* table, so a body VAULT writes is always one it can read back.
// Tags are never reused or renumbered: a changed meaning would need a new format version.
// ---------------------------------------------------------------------------------------------

enum class Type : std::uint8_t {
    Int,   // 8 bytes, signed, little-endian; must lie in [min, max]
    Bool,  // 1 byte, 0 or 1
    Text,  // UTF-8, at most max_bytes bytes
    List,  // up to `max` items, each: 4-byte length + UTF-8 text of at most max_bytes bytes
    Blob,  // raw bytes, at most max_bytes (W2: a site icon's PNG)
};

struct Spec {
    std::uint8_t tag;
    Type type;
    bool required;
    std::size_t max_bytes;  // Text: whole value; List: each item
    std::int64_t min;       // Int: smallest allowed value
    std::int64_t max;       // Int: largest allowed value; List: most items
};

constexpr std::int64_t kInt64Min = std::numeric_limits<std::int64_t>::min();
constexpr std::int64_t kInt64Max = std::numeric_limits<std::int64_t>::max();

constexpr Spec any_int(std::uint8_t tag) { return {tag, Type::Int, true, 8, kInt64Min, kInt64Max}; }
constexpr Spec optional_int(std::uint8_t tag) { return {tag, Type::Int, false, 8, kInt64Min, kInt64Max}; }
// Positions ("My order", sidebar order) and settings/preset numbers are never negative.
constexpr Spec small_int(std::uint8_t tag, std::int64_t max = kMaxSmallNumber) {
    return {tag, Type::Int, true, 8, 0, max};
}
constexpr Spec position_int(std::uint8_t tag) { return {tag, Type::Int, true, 8, 0, kInt64Max}; }
constexpr Spec boolean(std::uint8_t tag) { return {tag, Type::Bool, true, 1, 0, 1}; }
// A yes/no added later: records saved before it existed leave it out, and the reader then uses
// the default.
constexpr Spec optional_boolean(std::uint8_t tag) { return {tag, Type::Bool, false, 1, 0, 1}; }
constexpr Spec text(std::uint8_t tag, std::size_t max_bytes) { return {tag, Type::Text, true, max_bytes, 0, 0}; }
constexpr Spec blob(std::uint8_t tag, std::size_t max_bytes) { return {tag, Type::Blob, true, max_bytes, 0, 0}; }
constexpr Spec list(std::uint8_t tag, std::size_t item_bytes, std::size_t max_items) {
    return {tag, Type::List, true, item_bytes, 0, static_cast<std::int64_t>(max_items)};
}

// A view of one kind's table (like std::span, which C++17 doesn't have).
struct Table {
    const Spec* specs;
    std::size_t count;

    [[nodiscard]] const Spec* find(std::uint8_t tag) const {
        for (std::size_t i = 0; i < count; ++i) {
            if (specs[i].tag == tag) {
                return &specs[i];
            }
        }
        return nullptr;
    }
};

template <std::size_t N>
constexpr Table table_of(const std::array<Spec, N>& specs) { return {specs.data(), N}; }

// --- Credential details (Kind::Credential). Entry::password is NOT here: it has its own body. ---
namespace credential {
constexpr std::uint8_t kId = 1;          // the app's own number for the item
constexpr std::uint8_t kTitle = 2;
constexpr std::uint8_t kSubtitle = 3;    // the short description
constexpr std::uint8_t kUsername = 4;
constexpr std::uint8_t kWebsite = 5;     // Entry::url
constexpr std::uint8_t kNotes = 6;
constexpr std::uint8_t kTags = 7;
constexpr std::uint8_t kCategory = 8;    // optional: left out = no category
constexpr std::uint8_t kFavorite = 9;
constexpr std::uint8_t kCreated = 10;
constexpr std::uint8_t kUpdated = 11;
constexpr std::uint8_t kLastUsed = 12;
constexpr std::uint8_t kPosition = 13;   // place in "My order", 0 = top
// M16: whether the credential has a password (in the `secrets` table). Kept in the details so the
// list, search and filters can show "no password" without decrypting any password.
constexpr std::uint8_t kHasPassword = 14;
// R4: when the password was last set (Entry::password_changed_at). Optional: credentials saved
// before R4 don't have it, and it is left out while it is 0.
constexpr std::uint8_t kPasswordChanged = 15;
constexpr std::array<Spec, 15> kSpecs = {{
    any_int(kId),
    text(kTitle, kMaxTitleBytes),
    text(kSubtitle, kMaxSubtitleBytes),
    text(kUsername, kMaxUsernameBytes),
    text(kWebsite, kMaxWebsiteBytes),
    text(kNotes, kMaxNotesBytes),
    list(kTags, kMaxTagBytes, kMaxTags),
    optional_int(kCategory),
    boolean(kFavorite),
    any_int(kCreated),
    any_int(kUpdated),
    any_int(kLastUsed),
    position_int(kPosition),
    boolean(kHasPassword),
    optional_int(kPasswordChanged),
}};
}  // namespace credential

// --- A credential's password (Kind::Password, the `secrets` table) ---
namespace password {
constexpr std::uint8_t kPassword = 1;
constexpr std::array<Spec, 1> kSpecs = {{text(kPassword, kMaxPasswordBytes)}};
}  // namespace password

// --- Category (Kind::Category) ---
namespace category {
constexpr std::uint8_t kId = 1;
constexpr std::uint8_t kName = 2;
constexpr std::uint8_t kIcon = 3;
constexpr std::uint8_t kPosition = 4;  // place in the sidebar, 0 = first
constexpr std::array<Spec, 4> kSpecs = {{
    any_int(kId),
    text(kName, kMaxCategoryNameBytes),
    text(kIcon, kMaxIconNameBytes),
    position_int(kPosition),
}};
}  // namespace category

// --- Settings (Kind::Settings) ---
namespace settings {
constexpr std::uint8_t kAutoLockMinutes = 1;
constexpr std::uint8_t kLockWarningSeconds = 2;
constexpr std::uint8_t kLockFromUnlock = 3;
constexpr std::uint8_t kLockWithWindows = 4;
constexpr std::uint8_t kClipboardSeconds = 5;
constexpr std::uint8_t kDefaultCategory = 6;  // optional: left out = Uncategorized
constexpr std::uint8_t kRevealHideSeconds = 7;
constexpr std::uint8_t kLockOnMinimize = 8;
constexpr std::uint8_t kRememberSearches = 9;
constexpr std::uint8_t kRecentGenerations = 10;
constexpr std::uint8_t kRecentMinutes = 11;
constexpr std::uint8_t kGeneratorPreset = 12;
constexpr std::uint8_t kPasswordLength = 13;
constexpr std::uint8_t kPassphraseWords = 14;
// R5: show tooltips. Optional: settings saved before R5 don't have it (tooltips stay on).
constexpr std::uint8_t kShowTooltips = 15;
// W2: show website icons. Optional: left out while on (the default), like settings saved before W2.
constexpr std::uint8_t kShowWebsiteIcons = 16;
// B1: when the last backup was made. Optional: left out while 0 (never), like settings before B1.
constexpr std::uint8_t kLastBackupAt = 17;
// B1: the backups made, newest first. Each item is "<seconds>\t<UTF-8 path>". Optional: left out
// while there are none, like settings saved before it.
constexpr std::uint8_t kBackups = 18;
constexpr std::size_t kMaxBackupItemBytes = 24 + kMaxBackupPathBytes;
// D1: keep previous passwords. Optional: left out while on (the default), like settings before D1.
constexpr std::uint8_t kKeepPasswordHistory = 19;
constexpr std::array<Spec, 19> kSpecs = {{
    small_int(kAutoLockMinutes),
    small_int(kLockWarningSeconds),
    boolean(kLockFromUnlock),
    boolean(kLockWithWindows),
    small_int(kClipboardSeconds),
    optional_int(kDefaultCategory),
    small_int(kRevealHideSeconds),
    boolean(kLockOnMinimize),
    boolean(kRememberSearches),
    boolean(kRecentGenerations),
    small_int(kRecentMinutes),
    text(kGeneratorPreset, kMaxPresetNameBytes),
    small_int(kPasswordLength),
    small_int(kPassphraseWords),
    optional_boolean(kShowTooltips),
    optional_boolean(kShowWebsiteIcons),
    optional_int(kLastBackupAt),
    {kBackups, Type::List, false, kMaxBackupItemBytes, 0, static_cast<std::int64_t>(kMaxBackupHistory)},
    optional_boolean(kKeepPasswordHistory),
}};
}  // namespace settings

// --- Generator preset (Kind::GeneratorPreset). Tags are grouped: 1-9 the preset itself,
// 10-39 Characters, 40-69 Words, 70+ PIN, so each group has room to grow. ---
namespace preset {
constexpr std::uint8_t kName = 1;
constexpr std::uint8_t kKind = 2;      // 0 Characters, 1 Words, 2 Pin
constexpr std::uint8_t kWordList = 3;  // 0 EFF Large, 1 EFF Short
// Characters (GeneratorOptions)
constexpr std::uint8_t kLength = 10;
constexpr std::uint8_t kUppercase = 11;
constexpr std::uint8_t kLowercase = 12;
constexpr std::uint8_t kDigits = 13;
constexpr std::uint8_t kSymbols = 14;
constexpr std::uint8_t kExcludeSimilar = 15;
constexpr std::uint8_t kAvoidAmbiguous = 16;
constexpr std::uint8_t kMinUppercase = 17;
constexpr std::uint8_t kMinLowercase = 18;
constexpr std::uint8_t kMinDigits = 19;
constexpr std::uint8_t kMinSymbols = 20;
constexpr std::uint8_t kCustomSymbols = 21;
constexpr std::uint8_t kExcludeChars = 22;
constexpr std::uint8_t kStartWithLetter = 23;
constexpr std::uint8_t kNoSymbolAtEnds = 24;
constexpr std::uint8_t kNoRepeatedCharacters = 25;
constexpr std::uint8_t kNoIdenticalNeighbours = 26;
constexpr std::uint8_t kNoSequences = 27;
// Words (PassphraseOptions)
constexpr std::uint8_t kWords = 40;
constexpr std::uint8_t kMinWordLength = 41;
constexpr std::uint8_t kMaxWordLength = 42;
constexpr std::uint8_t kMinTotalLength = 43;
constexpr std::uint8_t kMaxTotalLength = 44;
constexpr std::uint8_t kNoRepeatedWords = 45;
constexpr std::uint8_t kUniqueFirstLetters = 46;
constexpr std::uint8_t kCapitalization = 47;  // Capitalization, 0..5
constexpr std::uint8_t kSeparator = 48;
constexpr std::uint8_t kRandomSeparator = 49;
constexpr std::uint8_t kPhraseDigits = 50;
constexpr std::uint8_t kDigitPlacement = 51;  // Placement, 0..4
constexpr std::uint8_t kPhraseSymbols = 52;
constexpr std::uint8_t kSymbolPlacement = 53;  // Placement, 0..4
constexpr std::uint8_t kSymbolSet = 54;
constexpr std::uint8_t kPadToLength = 55;
// PIN (PinOptions)
constexpr std::uint8_t kPinDigits = 70;
constexpr std::uint8_t kNoRepeatsInARow = 71;
constexpr std::uint8_t kNoPatterns = 72;

// The largest value of each enum, as stored.
constexpr std::int64_t kMaxPresetKind = static_cast<std::int64_t>(GeneratorPreset::Kind::Pin);
constexpr std::int64_t kMaxCapitalization = static_cast<std::int64_t>(Capitalization::RandomLetters);
constexpr std::int64_t kMaxPlacement = static_cast<std::int64_t>(Placement::Spread);

constexpr std::array<Spec, 40> kSpecs = {{
    text(kName, kMaxPresetNameBytes),
    small_int(kKind, kMaxPresetKind),
    small_int(kWordList, 1),
    small_int(kLength),
    boolean(kUppercase),
    boolean(kLowercase),
    boolean(kDigits),
    boolean(kSymbols),
    boolean(kExcludeSimilar),
    boolean(kAvoidAmbiguous),
    small_int(kMinUppercase),
    small_int(kMinLowercase),
    small_int(kMinDigits),
    small_int(kMinSymbols),
    text(kCustomSymbols, kMaxSymbolsBytes),
    text(kExcludeChars, kMaxSymbolsBytes),
    boolean(kStartWithLetter),
    boolean(kNoSymbolAtEnds),
    boolean(kNoRepeatedCharacters),
    boolean(kNoIdenticalNeighbours),
    boolean(kNoSequences),
    small_int(kWords),
    small_int(kMinWordLength),
    small_int(kMaxWordLength),
    small_int(kMinTotalLength),
    small_int(kMaxTotalLength),
    boolean(kNoRepeatedWords),
    boolean(kUniqueFirstLetters),
    small_int(kCapitalization, kMaxCapitalization),
    text(kSeparator, kMaxSeparatorBytes),
    boolean(kRandomSeparator),
    small_int(kPhraseDigits),
    small_int(kDigitPlacement, kMaxPlacement),
    small_int(kPhraseSymbols),
    small_int(kSymbolPlacement, kMaxPlacement),
    text(kSymbolSet, kMaxSymbolsBytes),
    small_int(kPadToLength),
    small_int(kPinDigits),
    boolean(kNoRepeatsInARow),
    boolean(kNoPatterns),
}};
}  // namespace preset

// --- Site icon (Kind::SiteIcon, W2) ---
namespace icon {
constexpr std::uint8_t kHost = 1;       // site_icon::icon_host's form, e.g. "github.com"
constexpr std::uint8_t kCheckedAt = 2;  // when the site was last asked, seconds since 1970
constexpr std::uint8_t kPng = 3;        // empty = the site had no usable icon (always written, so a cut-off body is refused)
constexpr std::array<Spec, 3> kSpecs = {{
    text(kHost, site_icon::kMaxHostLength),
    position_int(kCheckedAt),
    blob(kPng, site_icon::kMaxStoredBytes),
}};
}  // namespace icon

// --- Site banner (Kind::SiteBanner, W3): the same three fields, with a JPEG ---
namespace banner {
constexpr std::uint8_t kHost = 1;
constexpr std::uint8_t kCheckedAt = 2;
constexpr std::uint8_t kJpeg = 3;  // empty = the site had no usable preview picture
constexpr std::array<Spec, 3> kSpecs = {{
    text(kHost, site_icon::kMaxHostLength),
    position_int(kCheckedAt),
    blob(kJpeg, site_icon::kMaxStoredBannerBytes),
}};
}  // namespace banner

// --- A credential's activity (Kind::History, D1) ---
namespace activity {
constexpr std::uint8_t kCredential = 1;  // the credential's app id
// The events, newest first, each kEventSize bytes: the time (8 bytes), the kind (1 byte), the
// fields an edit changed (4 bytes).
constexpr std::uint8_t kEvents = 2;
constexpr std::size_t kEventSize = 13;
constexpr std::array<Spec, 2> kSpecs = {{
    {kCredential, Type::Int, true, 8, 1, kInt64Max},
    blob(kEvents, history::kMaxEvents * kEventSize),
}};
}  // namespace activity

// --- A previous password's details (Kind::OldPassword, D1); the password is its secret ---
namespace old_password {
constexpr std::uint8_t kCredential = 1;
constexpr std::uint8_t kRetiredAt = 2;  // when it was replaced, seconds since 1970
constexpr std::uint8_t kSequence = 3;   // the order they were replaced in (higher = later)
constexpr std::array<Spec, 3> kSpecs = {{
    {kCredential, Type::Int, true, 8, 1, kInt64Max},
    position_int(kRetiredAt),
    position_int(kSequence),
}};
}  // namespace old_password

constexpr std::size_t kHeaderSize = 2;     // version byte + kind byte
constexpr std::size_t kFieldOverhead = 5;  // tag byte + 4-byte length
constexpr std::size_t kListItemOverhead = 4;
constexpr std::size_t kInt64Size = 8;

bool is_known_kind(std::uint8_t value) {
    return value >= static_cast<std::uint8_t>(Kind::Credential) &&
           value <= static_cast<std::uint8_t>(Kind::OldPassword);
}

// ---------------------------------------------------------------------------------------------
// Little-endian helpers. Done byte by byte with shifts, so the result is the same on every
// computer, whatever order its own memory uses.
// ---------------------------------------------------------------------------------------------

std::uint32_t read_u32(const unsigned char* p) {
    return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

std::int64_t read_i64(const unsigned char* p) {
    std::uint64_t u = 0;
    for (int i = 7; i >= 0; --i) {
        u = (u << 8) | p[i];
    }
    // Turn the unsigned bit pattern into a signed number without relying on how the compiler
    // converts out-of-range values (that is only fully defined from C++20 on).
    if (u <= static_cast<std::uint64_t>(kInt64Max)) {
        return static_cast<std::int64_t>(u);
    }
    return -static_cast<std::int64_t>(~u) - 1;  // two's complement: -(~u) - 1 == u - 2^64
}

void append_u32(Bytes& out, std::uint32_t value) {
    for (int i = 0; i < 4; ++i) {
        out.push_back(static_cast<unsigned char>((value >> (8 * i)) & 0xFF));
    }
}

void append_i64(Bytes& out, std::int64_t value) {
    // Signed -> unsigned conversion is well defined (modulo 2^64): exactly two's complement.
    const auto u = static_cast<std::uint64_t>(value);
    for (int i = 0; i < 8; ++i) {
        out.push_back(static_cast<unsigned char>((u >> (8 * i)) & 0xFF));
    }
}

// Text VAULT stores: valid UTF-8 without the zero character. A zero byte would cut the text short
// in any code that treats it as a C string, and nothing typed in VAULT contains one.
bool is_valid_text(const unsigned char* data, std::size_t size) {
    const std::string_view view(reinterpret_cast<const char*>(data), size);
    return view.find('\0') == std::string_view::npos && is_valid_utf8(view);
}

// The largest encoded size of a list field: every item at its longest.
std::size_t max_list_bytes(const Spec& spec) {
    return static_cast<std::size_t>(spec.max) * (kListItemOverhead + spec.max_bytes);
}

// Checks a list value: items, each a 4-byte length + valid text of at most max_bytes; at most
// `max` items; nothing left over. Calls `each(data, size)` per item if given.
template <typename Each>
bool walk_list(const Spec& spec, const unsigned char* data, std::size_t size, Each each) {
    std::size_t at = 0;
    std::int64_t items = 0;
    while (at < size) {
        if (size - at < kListItemOverhead) {
            return false;  // a cut-off length
        }
        const std::uint32_t length = read_u32(data + at);
        at += kListItemOverhead;
        if (length > spec.max_bytes || length > size - at) {
            return false;
        }
        if (!is_valid_text(data + at, length)) {
            return false;
        }
        if (++items > spec.max) {
            return false;
        }
        each(data + at, static_cast<std::size_t>(length));
        at += length;
    }
    return true;
}

// ---------------------------------------------------------------------------------------------
// Parsing
// ---------------------------------------------------------------------------------------------

// Where each field's value lies inside the body (pointers into the caller's buffer: nothing is
// copied while checking, so no extra copies of a password are made).
struct FieldView {
    bool present = false;
    const unsigned char* data = nullptr;
    std::size_t size = 0;
};

class Fields {
public:
    std::array<FieldView, 256> views{};  // indexed by tag

    [[nodiscard]] bool has(std::uint8_t tag) const { return views[tag].present; }
    [[nodiscard]] std::int64_t integer(std::uint8_t tag) const { return read_i64(views[tag].data); }
    [[nodiscard]] int small(std::uint8_t tag) const {
        // Safe: the table limited the value to [0, kMaxSmallNumber] (or a smaller enum maximum).
        return static_cast<int>(integer(tag));
    }
    [[nodiscard]] bool flag(std::uint8_t tag) const { return views[tag].data[0] == 1; }
    [[nodiscard]] std::string text(std::uint8_t tag) const {
        return std::string(reinterpret_cast<const char*>(views[tag].data), views[tag].size);
    }
    [[nodiscard]] Bytes blob(std::uint8_t tag) const {
        return Bytes(views[tag].data, views[tag].data + views[tag].size);
    }
    [[nodiscard]] std::vector<std::string> list(const Spec& spec) const {
        std::vector<std::string> items;
        const FieldView& view = views[spec.tag];
        walk_list(spec, view.data, view.size, [&items](const unsigned char* data, std::size_t size) {
            items.emplace_back(reinterpret_cast<const char*>(data), size);
        });
        return items;
    }
};

// The unpadded content of a padded body, after checking the padding, the version and the kind.
// `size` is the length of everything except the padding.
std::optional<std::size_t> open_body(const unsigned char* data, std::size_t size, Kind kind) {
    const std::optional<std::size_t> content = unpadded_size(data, size);
    if (!content || *content < kHeaderSize) {
        return std::nullopt;
    }
    if (data[0] != kFormatVersion || data[1] != static_cast<std::uint8_t>(kind)) {
        return std::nullopt;
    }
    return content;
}

// Reads every field of a body of `kind` into `out`, checking each against `table`. False for
// anything malformed; see the rules in record_format.h.
bool parse_fields(const unsigned char* data, std::size_t size, Kind kind, Table table, Fields& out) {
    const std::optional<std::size_t> content = open_body(data, size, kind);
    if (!content) {
        return false;
    }
    const std::size_t end = *content;
    std::size_t at = kHeaderSize;
    int last_tag = 0;  // tags must rise strictly; 0 is never a tag
    while (at < end) {
        if (end - at < kFieldOverhead) {
            return false;  // a cut-off tag or length
        }
        const std::uint8_t tag = data[at];
        const std::uint32_t length = read_u32(data + at + 1);
        at += kFieldOverhead;
        if (tag <= last_tag) {
            return false;  // out of order or repeated
        }
        last_tag = tag;
        const Spec* spec = table.find(tag);
        if (spec == nullptr) {
            return false;  // unknown tag: refused (see record_format.h for why)
        }
        if (length > end - at) {
            return false;  // claims more bytes than are left
        }
        const unsigned char* value = data + at;
        switch (spec->type) {
        case Type::Int: {
            if (length != kInt64Size) {
                return false;
            }
            const std::int64_t number = read_i64(value);
            if (number < spec->min || number > spec->max) {
                return false;
            }
            break;
        }
        case Type::Bool:
            if (length != 1 || value[0] > 1) {
                return false;
            }
            break;
        case Type::Text:
            if (length > spec->max_bytes || !is_valid_text(value, length)) {
                return false;
            }
            break;
        case Type::Blob:
            if (length > spec->max_bytes) {
                return false;
            }
            break;
        case Type::List:
            if (length > max_list_bytes(*spec) ||
                !walk_list(*spec, value, length, [](const unsigned char*, std::size_t) {})) {
                return false;
            }
            break;
        }
        out.views[tag] = {true, value, length};
        at += length;
    }
    for (std::size_t i = 0; i < table.count; ++i) {
        if (table.specs[i].required && !out.views[table.specs[i].tag].present) {
            return false;
        }
    }
    return true;
}

// ---------------------------------------------------------------------------------------------
// Encoding
// ---------------------------------------------------------------------------------------------

// Appends fields to a body, checking each value against the kind's table exactly as the parser
// will. Any problem (unknown tag, tag out of order, value too long or out of range, bad UTF-8)
// turns `ok()` false and the body must be thrown away.
class Writer {
public:
    Writer(Bytes& out, Kind kind, Table table) : out_(out), table_(table) {
        out_.push_back(kFormatVersion);
        out_.push_back(static_cast<std::uint8_t>(kind));
    }

    void integer(std::uint8_t tag, std::int64_t value) {
        const Spec* spec = begin(tag, Type::Int);
        if (spec == nullptr || value < spec->min || value > spec->max) {
            ok_ = false;
            return;
        }
        header(tag, kInt64Size);
        append_i64(out_, value);
    }

    void flag(std::uint8_t tag, bool value) {
        if (begin(tag, Type::Bool) == nullptr) {
            return;
        }
        header(tag, 1);
        out_.push_back(value ? 1 : 0);
    }

    void text(std::uint8_t tag, std::string_view value) {
        const Spec* spec = begin(tag, Type::Text);
        const auto* bytes = reinterpret_cast<const unsigned char*>(value.data());
        if (spec == nullptr || value.size() > spec->max_bytes || !is_valid_text(bytes, value.size())) {
            ok_ = false;
            return;
        }
        header(tag, value.size());
        out_.insert(out_.end(), bytes, bytes + value.size());
    }

    void list(std::uint8_t tag, const std::vector<std::string>& items) {
        const Spec* spec = begin(tag, Type::List);
        if (spec == nullptr || items.size() > static_cast<std::size_t>(spec->max)) {
            ok_ = false;
            return;
        }
        std::size_t total = 0;
        for (const std::string& item : items) {
            const auto* bytes = reinterpret_cast<const unsigned char*>(item.data());
            if (item.size() > spec->max_bytes || !is_valid_text(bytes, item.size())) {
                ok_ = false;
                return;
            }
            total += kListItemOverhead + item.size();
        }
        header(tag, total);
        for (const std::string& item : items) {
            append_u32(out_, static_cast<std::uint32_t>(item.size()));
            out_.insert(out_.end(), item.begin(), item.end());
        }
    }

    void blob(std::uint8_t tag, const Bytes& value) {
        const Spec* spec = begin(tag, Type::Blob);
        if (spec == nullptr || value.size() > spec->max_bytes) {
            ok_ = false;
            return;
        }
        header(tag, value.size());
        out_.insert(out_.end(), value.begin(), value.end());
    }

    // True if every value was valid and every required field was written.
    [[nodiscard]] bool ok() const {
        if (!ok_) {
            return false;
        }
        for (std::size_t i = 0; i < table_.count; ++i) {
            if (table_.specs[i].required && !written_[table_.specs[i].tag]) {
                return false;
            }
        }
        return true;
    }

private:
    // The spec for `tag` if it may be written now (known, of this type, after the last tag).
    const Spec* begin(std::uint8_t tag, Type type) {
        const Spec* spec = table_.find(tag);
        if (!ok_ || spec == nullptr || spec->type != type || tag <= last_tag_) {
            ok_ = false;
            return nullptr;
        }
        last_tag_ = tag;
        written_[tag] = true;
        return spec;
    }

    void header(std::uint8_t tag, std::size_t length) {
        out_.push_back(tag);
        // Every length fits easily: the caps above keep each value far below 4 GB.
        append_u32(out_, static_cast<std::uint32_t>(length));
    }

    Bytes& out_;
    Table table_;
    int last_tag_ = 0;
    bool ok_ = true;
    std::array<bool, 256> written_{};
};

// Pads a finished body, or nothing if the writer refused a value or it would be too big.
std::optional<Bytes> finish(Bytes body, const Writer& writer) {
    if (!writer.ok() || !pad(body)) {
        return std::nullopt;
    }
    return body;
}

// The padded size of `content` bytes: the next multiple of the block, always at least 1 more.
constexpr std::size_t padded_size(std::size_t content) {
    return (content / kPaddingBlock + 1) * kPaddingBlock;
}

}  // namespace

// ---------------------------------------------------------------------------------------------
// UTF-8
// ---------------------------------------------------------------------------------------------

bool is_valid_utf8(std::string_view text) {
    // Follows the table of well-formed byte sequences in the Unicode Standard (Table 3-7).
    const auto* p = reinterpret_cast<const unsigned char*>(text.data());
    const std::size_t n = text.size();
    std::size_t i = 0;
    while (i < n) {
        const unsigned char c = p[i];
        if (c < 0x80) {  // ASCII
            ++i;
            continue;
        }
        std::size_t extra = 0;
        unsigned char low = 0x80;   // allowed range of the *second* byte
        unsigned char high = 0xBF;
        if (c >= 0xC2 && c <= 0xDF) {
            extra = 1;
        } else if (c == 0xE0) {
            extra = 2;
            low = 0xA0;  // no overlong 3-byte forms
        } else if (c >= 0xE1 && c <= 0xEC) {
            extra = 2;
        } else if (c == 0xED) {
            extra = 2;
            high = 0x9F;  // no surrogates (U+D800..U+DFFF)
        } else if (c >= 0xEE && c <= 0xEF) {
            extra = 2;
        } else if (c == 0xF0) {
            extra = 3;
            low = 0x90;  // no overlong 4-byte forms
        } else if (c >= 0xF1 && c <= 0xF3) {
            extra = 3;
        } else if (c == 0xF4) {
            extra = 3;
            high = 0x8F;  // nothing above U+10FFFF
        } else {
            return false;  // 0x80..0xC1 (continuation or overlong lead) or 0xF5..0xFF
        }
        if (n - i - 1 < extra) {
            return false;  // cut off
        }
        if (p[i + 1] < low || p[i + 1] > high) {
            return false;
        }
        for (std::size_t k = 2; k <= extra; ++k) {
            if (p[i + k] < 0x80 || p[i + k] > 0xBF) {
                return false;
            }
        }
        i += extra + 1;
    }
    return true;
}

// ---------------------------------------------------------------------------------------------
// Padding
// ---------------------------------------------------------------------------------------------

bool pad(Bytes& bytes) {
    const std::size_t content = bytes.size();
    if (content >= kMaxBodySize) {  // padding always adds at least one byte
        return false;
    }
    const std::size_t target = padded_size(content);
    if (target > kMaxBodySize) {
        return false;
    }
    bytes.resize(target);  // no reallocation if the caller reserved enough (see record_format.h)
    std::size_t padded = 0;
    // sodium_pad writes 0x80 then zeros after the content (ISO/IEC 7816-4).
    if (sodium_pad(&padded, bytes.data(), content, kPaddingBlock, bytes.size()) != 0 || padded != target) {
        bytes.resize(content);
        return false;
    }
    return true;
}

std::optional<std::size_t> unpadded_size(const unsigned char* data, std::size_t size) {
    if (data == nullptr || size == 0 || size % kPaddingBlock != 0 || size > kMaxBodySize) {
        return std::nullopt;
    }
    std::size_t content = 0;
    if (sodium_unpad(&content, data, size, kPaddingBlock) != 0) {
        return std::nullopt;
    }
    return content;
}

// ---------------------------------------------------------------------------------------------
// Encoding
// ---------------------------------------------------------------------------------------------

std::optional<Bytes> encode_credential(const Entry& entry, std::int64_t position) {
    namespace c = credential;
    Bytes body;
    Writer w(body, Kind::Credential, table_of(c::kSpecs));
    w.integer(c::kId, entry.id);
    w.text(c::kTitle, entry.title);
    w.text(c::kSubtitle, entry.subtitle);
    w.text(c::kUsername, entry.username);
    w.text(c::kWebsite, entry.url);
    w.text(c::kNotes, entry.notes);
    w.list(c::kTags, entry.tags);
    if (entry.category_id) {
        w.integer(c::kCategory, *entry.category_id);
    }
    w.flag(c::kFavorite, entry.favorite);
    w.integer(c::kCreated, entry.created_at);
    w.integer(c::kUpdated, entry.updated_at);
    w.integer(c::kLastUsed, entry.last_used_at);
    w.integer(c::kPosition, position);
    w.flag(c::kHasPassword, entry.has_password);
    if (entry.password_changed_at != 0) {
        w.integer(c::kPasswordChanged, entry.password_changed_at);
    }
    return finish(std::move(body), w);
}

std::optional<SecretBytes> encode_password(std::string_view value) {
    if (value.size() > kMaxPasswordBytes) {
        return std::nullopt;
    }
    // Reserve the final, padded size up front: the buffer then never moves, so no copy of the
    // password is left behind in freed memory.
    SecretBytes body;
    body.buffer().reserve(padded_size(kHeaderSize + kFieldOverhead + value.size()));
    Writer w(body.buffer(), Kind::Password, table_of(password::kSpecs));
    w.text(password::kPassword, value);
    if (!w.ok() || !pad(body.buffer())) {
        return std::nullopt;  // `body` wipes itself on the way out
    }
    return body;
}

std::optional<Bytes> encode_category(const Category& value, std::int64_t position) {
    namespace c = category;
    Bytes body;
    Writer w(body, Kind::Category, table_of(c::kSpecs));
    w.integer(c::kId, value.id);
    w.text(c::kName, value.name);
    w.text(c::kIcon, value.icon);
    w.integer(c::kPosition, position);
    return finish(std::move(body), w);
}

std::optional<Bytes> encode_settings(const Settings& value) {
    namespace s = settings;
    const Settings clean = sanitized(value);
    Bytes body;
    Writer w(body, Kind::Settings, table_of(s::kSpecs));
    w.integer(s::kAutoLockMinutes, clean.auto_lock_minutes);
    w.integer(s::kLockWarningSeconds, clean.lock_warning_seconds);
    w.flag(s::kLockFromUnlock, clean.lock_from_unlock);
    w.flag(s::kLockWithWindows, clean.lock_with_windows);
    w.integer(s::kClipboardSeconds, clean.clipboard_seconds);
    if (clean.default_category) {
        w.integer(s::kDefaultCategory, *clean.default_category);
    }
    w.integer(s::kRevealHideSeconds, clean.reveal_hide_seconds);
    w.flag(s::kLockOnMinimize, clean.lock_on_minimize);
    w.flag(s::kRememberSearches, clean.remember_searches);
    w.flag(s::kRecentGenerations, clean.recent_generations);
    w.integer(s::kRecentMinutes, clean.recent_minutes);
    w.text(s::kGeneratorPreset, clean.generator_preset);
    w.integer(s::kPasswordLength, clean.password_length);
    w.integer(s::kPassphraseWords, clean.passphrase_words);
    if (!clean.show_tooltips) {
        w.flag(s::kShowTooltips, false);  // left out while on (the default), like records saved before R5
    }
    if (!clean.show_website_icons) {
        w.flag(s::kShowWebsiteIcons, false);  // left out while on (the default), like records saved before W2
    }
    if (clean.last_backup_at > 0) {
        w.integer(s::kLastBackupAt, clean.last_backup_at);  // left out while never
    }
    if (!clean.backups.empty()) {
        std::vector<std::string> items;
        for (const BackupRecord& backup : clean.backups) {
            items.push_back(std::to_string(backup.at) + '\t' + backup.path);
        }
        w.list(s::kBackups, items);  // left out while none
    }
    if (!clean.keep_password_history) {
        w.flag(s::kKeepPasswordHistory, false);  // left out while on (the default)
    }
    return finish(std::move(body), w);
}

std::optional<Bytes> encode_generator_preset(const GeneratorPreset& value) {
    namespace p = preset;
    const GeneratorOptions& o = value.options;
    const PassphraseOptions& f = value.passphrase;
    Bytes body;
    Writer w(body, Kind::GeneratorPreset, table_of(p::kSpecs));
    w.text(p::kName, value.name);
    w.integer(p::kKind, static_cast<std::int64_t>(value.kind));
    w.integer(p::kWordList, value.word_list);
    w.integer(p::kLength, o.length);
    w.flag(p::kUppercase, o.uppercase);
    w.flag(p::kLowercase, o.lowercase);
    w.flag(p::kDigits, o.digits);
    w.flag(p::kSymbols, o.symbols);
    w.flag(p::kExcludeSimilar, o.exclude_similar);
    w.flag(p::kAvoidAmbiguous, o.avoid_ambiguous);
    w.integer(p::kMinUppercase, o.min_uppercase);
    w.integer(p::kMinLowercase, o.min_lowercase);
    w.integer(p::kMinDigits, o.min_digits);
    w.integer(p::kMinSymbols, o.min_symbols);
    w.text(p::kCustomSymbols, o.custom_symbols);
    w.text(p::kExcludeChars, o.exclude_chars);
    w.flag(p::kStartWithLetter, o.start_with_letter);
    w.flag(p::kNoSymbolAtEnds, o.no_symbol_at_ends);
    w.flag(p::kNoRepeatedCharacters, o.no_repeated_characters);
    w.flag(p::kNoIdenticalNeighbours, o.no_identical_neighbours);
    w.flag(p::kNoSequences, o.no_sequences);
    w.integer(p::kWords, f.words);
    w.integer(p::kMinWordLength, f.min_word_length);
    w.integer(p::kMaxWordLength, f.max_word_length);
    w.integer(p::kMinTotalLength, f.min_total_length);
    w.integer(p::kMaxTotalLength, f.max_total_length);
    w.flag(p::kNoRepeatedWords, f.no_repeated_words);
    w.flag(p::kUniqueFirstLetters, f.unique_first_letters);
    w.integer(p::kCapitalization, static_cast<std::int64_t>(f.capitalization));
    w.text(p::kSeparator, f.separator);
    w.flag(p::kRandomSeparator, f.random_separator);
    w.integer(p::kPhraseDigits, f.digits);
    w.integer(p::kDigitPlacement, static_cast<std::int64_t>(f.digit_placement));
    w.integer(p::kPhraseSymbols, f.symbols);
    w.integer(p::kSymbolPlacement, static_cast<std::int64_t>(f.symbol_placement));
    w.text(p::kSymbolSet, f.symbol_set);
    w.integer(p::kPadToLength, f.pad_to_length);
    w.integer(p::kPinDigits, value.pin.digits);
    w.flag(p::kNoRepeatsInARow, value.pin.no_repeats_in_a_row);
    w.flag(p::kNoPatterns, value.pin.no_patterns);
    return finish(std::move(body), w);
}

// ---------------------------------------------------------------------------------------------
// Decoding
// ---------------------------------------------------------------------------------------------

std::optional<Kind> kind_of(const Bytes& body) {
    const std::optional<std::size_t> content = unpadded_size(body.data(), body.size());
    if (!content || *content < kHeaderSize || body[0] != kFormatVersion || !is_known_kind(body[1])) {
        return std::nullopt;
    }
    return static_cast<Kind>(body[1]);
}

std::optional<CredentialRecord> decode_credential(const Bytes& body) {
    namespace c = credential;
    Fields f;
    if (!parse_fields(body.data(), body.size(), Kind::Credential, table_of(c::kSpecs), f)) {
        return std::nullopt;
    }
    CredentialRecord record;
    Entry& e = record.entry;
    e.id = f.integer(c::kId);
    e.title = f.text(c::kTitle);
    e.subtitle = f.text(c::kSubtitle);
    e.username = f.text(c::kUsername);
    e.url = f.text(c::kWebsite);
    e.notes = f.text(c::kNotes);
    e.tags = f.list(*table_of(c::kSpecs).find(c::kTags));  // found: kTags is in the table
    if (f.has(c::kCategory)) {
        e.category_id = f.integer(c::kCategory);
    }
    e.favorite = f.flag(c::kFavorite);
    e.created_at = f.integer(c::kCreated);
    e.updated_at = f.integer(c::kUpdated);
    e.last_used_at = f.integer(c::kLastUsed);
    record.position = f.integer(c::kPosition);
    e.has_password = f.flag(c::kHasPassword);
    if (f.has(c::kPasswordChanged)) {
        e.password_changed_at = f.integer(c::kPasswordChanged);
    }
    return record;
}

bool decode_password(const SecretBytes& body, std::string& out) {
    wipe_secret(out);
    Fields f;
    if (!parse_fields(body.data(), body.size(), Kind::Password, table_of(password::kSpecs), f)) {
        return false;
    }
    const FieldView& view = f.views[password::kPassword];
    // reserve() first, so assign() fills the string in place and never leaves a copy behind.
    out.reserve(view.size);
    out.assign(reinterpret_cast<const char*>(view.data), view.size);
    return true;
}

bool decode_password(const SecretBytes& body, SecretBytes& out) {
    out.clear();
    Fields f;
    if (!parse_fields(body.data(), body.size(), Kind::Password, table_of(password::kSpecs), f)) {
        return false;
    }
    const FieldView& view = f.views[password::kPassword];
    // Sized once and filled in place: the bytes only ever sit in memory that wipes itself.
    SecretBytes value(view.size);
    if (view.size > 0) {
        std::memcpy(value.data(), view.data, view.size);
    }
    out = std::move(value);
    return true;
}

std::optional<CategoryRecord> decode_category(const Bytes& body) {
    namespace c = category;
    Fields f;
    if (!parse_fields(body.data(), body.size(), Kind::Category, table_of(c::kSpecs), f)) {
        return std::nullopt;
    }
    CategoryRecord record;
    record.category.id = f.integer(c::kId);
    record.category.name = f.text(c::kName);
    record.category.icon = f.text(c::kIcon);
    record.position = f.integer(c::kPosition);
    return record;
}

std::optional<Settings> decode_settings(const Bytes& body) {
    namespace s = settings;
    Fields f;
    if (!parse_fields(body.data(), body.size(), Kind::Settings, table_of(s::kSpecs), f)) {
        return std::nullopt;
    }
    Settings value;
    value.auto_lock_minutes = f.small(s::kAutoLockMinutes);
    value.lock_warning_seconds = f.small(s::kLockWarningSeconds);
    value.lock_from_unlock = f.flag(s::kLockFromUnlock);
    value.lock_with_windows = f.flag(s::kLockWithWindows);
    value.clipboard_seconds = f.small(s::kClipboardSeconds);
    if (f.has(s::kDefaultCategory)) {
        value.default_category = f.integer(s::kDefaultCategory);
    }
    value.reveal_hide_seconds = f.small(s::kRevealHideSeconds);
    value.lock_on_minimize = f.flag(s::kLockOnMinimize);
    value.remember_searches = f.flag(s::kRememberSearches);
    value.recent_generations = f.flag(s::kRecentGenerations);
    value.recent_minutes = f.small(s::kRecentMinutes);
    value.generator_preset = f.text(s::kGeneratorPreset);
    value.password_length = f.small(s::kPasswordLength);
    value.passphrase_words = f.small(s::kPassphraseWords);
    value.show_tooltips = !f.has(s::kShowTooltips) || f.flag(s::kShowTooltips);  // left out: on
    value.show_website_icons = !f.has(s::kShowWebsiteIcons) || f.flag(s::kShowWebsiteIcons);  // left out: on
    value.keep_password_history = !f.has(s::kKeepPasswordHistory) || f.flag(s::kKeepPasswordHistory);  // left out: on
    value.last_backup_at = f.has(s::kLastBackupAt) ? std::max<std::int64_t>(0, f.integer(s::kLastBackupAt)) : 0;
    if (f.has(s::kBackups)) {
        for (const std::string& item : f.list(*table_of(s::kSpecs).find(s::kBackups))) {
            // "<seconds>\t<path>": an item that doesn't read that way is skipped, not an error.
            const std::size_t tab = item.find('\t');
            if (tab == std::string::npos || tab == 0 || tab > 19) {
                continue;
            }
            std::int64_t at = 0;
            bool digits = true;
            for (std::size_t i = 0; i < tab; ++i) {
                const char c = item[i];
                if (c < '0' || c > '9' || at > (kInt64Max - (c - '0')) / 10) {
                    digits = false;
                    break;
                }
                at = at * 10 + (c - '0');
            }
            if (digits) {
                value.backups.push_back(BackupRecord{at, item.substr(tab + 1)});
            }
        }
    }
    return sanitized(value);  // values from disk are always brought into range
}

std::optional<GeneratorPreset> decode_generator_preset(const Bytes& body) {
    namespace p = preset;
    Fields f;
    if (!parse_fields(body.data(), body.size(), Kind::GeneratorPreset, table_of(p::kSpecs), f)) {
        return std::nullopt;
    }
    GeneratorPreset value;
    GeneratorOptions& o = value.options;
    PassphraseOptions& w = value.passphrase;
    value.name = f.text(p::kName);
    value.kind = static_cast<GeneratorPreset::Kind>(f.small(p::kKind));  // range checked: 0..2
    value.word_list = f.small(p::kWordList);
    o.length = f.small(p::kLength);
    o.uppercase = f.flag(p::kUppercase);
    o.lowercase = f.flag(p::kLowercase);
    o.digits = f.flag(p::kDigits);
    o.symbols = f.flag(p::kSymbols);
    o.exclude_similar = f.flag(p::kExcludeSimilar);
    o.avoid_ambiguous = f.flag(p::kAvoidAmbiguous);
    o.min_uppercase = f.small(p::kMinUppercase);
    o.min_lowercase = f.small(p::kMinLowercase);
    o.min_digits = f.small(p::kMinDigits);
    o.min_symbols = f.small(p::kMinSymbols);
    o.custom_symbols = f.text(p::kCustomSymbols);
    o.exclude_chars = f.text(p::kExcludeChars);
    o.start_with_letter = f.flag(p::kStartWithLetter);
    o.no_symbol_at_ends = f.flag(p::kNoSymbolAtEnds);
    o.no_repeated_characters = f.flag(p::kNoRepeatedCharacters);
    o.no_identical_neighbours = f.flag(p::kNoIdenticalNeighbours);
    o.no_sequences = f.flag(p::kNoSequences);
    w.words = f.small(p::kWords);
    w.min_word_length = f.small(p::kMinWordLength);
    w.max_word_length = f.small(p::kMaxWordLength);
    w.min_total_length = f.small(p::kMinTotalLength);
    w.max_total_length = f.small(p::kMaxTotalLength);
    w.no_repeated_words = f.flag(p::kNoRepeatedWords);
    w.unique_first_letters = f.flag(p::kUniqueFirstLetters);
    w.capitalization = static_cast<Capitalization>(f.small(p::kCapitalization));  // 0..5
    w.separator = f.text(p::kSeparator);
    w.random_separator = f.flag(p::kRandomSeparator);
    w.digits = f.small(p::kPhraseDigits);
    w.digit_placement = static_cast<Placement>(f.small(p::kDigitPlacement));  // 0..4
    w.symbols = f.small(p::kPhraseSymbols);
    w.symbol_placement = static_cast<Placement>(f.small(p::kSymbolPlacement));  // 0..4
    w.symbol_set = f.text(p::kSymbolSet);
    w.pad_to_length = f.small(p::kPadToLength);
    value.pin.digits = f.small(p::kPinDigits);
    value.pin.no_repeats_in_a_row = f.flag(p::kNoRepeatsInARow);
    value.pin.no_patterns = f.flag(p::kNoPatterns);
    return value;
}

std::optional<Bytes> encode_site_icon(const site_icon::SiteIcon& value) {
    namespace i = icon;
    // Only what VAULT itself would have made: a host icon_host() gives back unchanged, and a PNG
    // that looks like the ones VAULT draws (or none).
    const std::optional<std::string> host = site_icon::icon_host(value.host);
    if (!host || *host != value.host || (!value.png.empty() && !site_icon::is_stored_png(value.png))) {
        return std::nullopt;
    }
    Bytes body;
    body.reserve(padded_size(kHeaderSize + 3 * kFieldOverhead + value.host.size() + kInt64Size + value.png.size()));
    Writer w(body, Kind::SiteIcon, table_of(i::kSpecs));
    w.text(i::kHost, value.host);
    w.integer(i::kCheckedAt, value.checked_at);
    w.blob(i::kPng, value.png);
    return finish(std::move(body), w);
}

std::optional<site_icon::SiteIcon> decode_site_icon(const Bytes& body) {
    namespace i = icon;
    Fields f;
    if (!parse_fields(body.data(), body.size(), Kind::SiteIcon, table_of(i::kSpecs), f)) {
        return std::nullopt;
    }
    site_icon::SiteIcon value;
    value.host = f.text(i::kHost);
    value.checked_at = f.integer(i::kCheckedAt);
    value.png = f.blob(i::kPng);
    // The same checks as when writing: a record someone else made is refused.
    const std::optional<std::string> host = site_icon::icon_host(value.host);
    if (!host || *host != value.host || (!value.png.empty() && !site_icon::is_stored_png(value.png))) {
        return std::nullopt;
    }
    return value;
}

std::optional<Bytes> encode_site_banner(const site_icon::SiteBanner& value) {
    namespace b = banner;
    const std::optional<std::string> host = site_icon::icon_host(value.host);
    if (!host || *host != value.host || (!value.jpeg.empty() && !site_icon::is_stored_jpeg(value.jpeg))) {
        return std::nullopt;
    }
    Bytes body;
    body.reserve(padded_size(kHeaderSize + 3 * kFieldOverhead + value.host.size() + kInt64Size + value.jpeg.size()));
    Writer w(body, Kind::SiteBanner, table_of(b::kSpecs));
    w.text(b::kHost, value.host);
    w.integer(b::kCheckedAt, value.checked_at);
    w.blob(b::kJpeg, value.jpeg);
    return finish(std::move(body), w);
}

std::optional<site_icon::SiteBanner> decode_site_banner(const Bytes& body) {
    namespace b = banner;
    Fields f;
    if (!parse_fields(body.data(), body.size(), Kind::SiteBanner, table_of(b::kSpecs), f)) {
        return std::nullopt;
    }
    site_icon::SiteBanner value;
    value.host = f.text(b::kHost);
    value.checked_at = f.integer(b::kCheckedAt);
    value.jpeg = f.blob(b::kJpeg);
    const std::optional<std::string> host = site_icon::icon_host(value.host);
    if (!host || *host != value.host || (!value.jpeg.empty() && !site_icon::is_stored_jpeg(value.jpeg))) {
        return std::nullopt;
    }
    return value;
}

std::optional<Bytes> encode_history(const HistoryRecord& value) {
    namespace a = activity;
    if (value.events.size() > history::kMaxEvents) {
        return std::nullopt;
    }
    Bytes events;
    events.reserve(value.events.size() * a::kEventSize);
    for (const history::Event& event : value.events) {
        if (event.at < 0 || !history::is_known_kind(static_cast<std::uint8_t>(event.kind)) ||
            (event.fields & ~history::kAllFields) != 0) {
            return std::nullopt;
        }
        append_i64(events, event.at);
        events.push_back(static_cast<std::uint8_t>(event.kind));
        append_u32(events, event.fields);
    }
    Bytes body;
    body.reserve(padded_size(kHeaderSize + 2 * kFieldOverhead + kInt64Size + events.size()));
    Writer w(body, Kind::History, table_of(a::kSpecs));
    w.integer(a::kCredential, value.credential_id);
    w.blob(a::kEvents, events);
    return finish(std::move(body), w);
}

std::optional<HistoryRecord> decode_history(const Bytes& body) {
    namespace a = activity;
    Fields f;
    if (!parse_fields(body.data(), body.size(), Kind::History, table_of(a::kSpecs), f)) {
        return std::nullopt;
    }
    HistoryRecord value;
    value.credential_id = f.integer(a::kCredential);
    const Bytes events = f.blob(a::kEvents);
    if (events.size() % a::kEventSize != 0) {
        return std::nullopt;
    }
    for (std::size_t at = 0; at < events.size(); at += a::kEventSize) {
        const unsigned char* p = events.data() + at;
        history::Event event;
        event.at = read_i64(p);
        const std::uint8_t kind = p[8];
        event.fields = read_u32(p + 9);
        if (event.at < 0 || !history::is_known_kind(kind) || (event.fields & ~history::kAllFields) != 0) {
            return std::nullopt;
        }
        event.kind = static_cast<history::EventKind>(kind);
        value.events.push_back(event);
    }
    return value;
}

std::optional<Bytes> encode_old_password(const OldPasswordRecord& value) {
    namespace o = old_password;
    Bytes body;
    body.reserve(padded_size(kHeaderSize + 3 * (kFieldOverhead + kInt64Size)));
    Writer w(body, Kind::OldPassword, table_of(o::kSpecs));
    w.integer(o::kCredential, value.credential_id);
    w.integer(o::kRetiredAt, value.retired_at);
    w.integer(o::kSequence, value.sequence);
    return finish(std::move(body), w);
}

std::optional<OldPasswordRecord> decode_old_password(const Bytes& body) {
    namespace o = old_password;
    Fields f;
    if (!parse_fields(body.data(), body.size(), Kind::OldPassword, table_of(o::kSpecs), f)) {
        return std::nullopt;
    }
    return OldPasswordRecord{f.integer(o::kCredential), f.integer(o::kRetiredAt), f.integer(o::kSequence)};
}

}  // namespace vault::core::record
