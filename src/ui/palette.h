#pragma once

// VAULT's colour palette in code. It mirrors docs/design/palette.md exactly:
// change a colour there first, then here. This is the only file in src/ui/ that
// contains hex colours; everything else uses these names.

namespace vault::ui::palette {

// Primary accents
inline constexpr const char* kColorPrimary = "#0865F5";
inline constexpr const char* kColorBlue = "#2563EB";
inline constexpr const char* kColorCyan = "#16C8FF";
inline constexpr const char* kColorSky = "#38BDF8";
inline constexpr const char* kColorDeepBlue = "#123D8C";

// Backgrounds
inline constexpr const char* kBgMain = "#050B14";
inline constexpr const char* kBgDeep = "#07111F";
inline constexpr const char* kBgSecondary = "#0B1728";
inline constexpr const char* kBgPanel = "#101F35";
inline constexpr const char* kBgElevated = "#162A45";
inline constexpr const char* kBgCard = "#1B304B";

// Typography
inline constexpr const char* kTextPrimary = "#F4F7FB";
inline constexpr const char* kTextSecondary = "#B8C7DA";
inline constexpr const char* kTextMuted = "#7E91AA";
inline constexpr const char* kTextDisabled = "#52647A";

// Status
inline constexpr const char* kSuccess = "#22C55E";
inline constexpr const char* kWarning = "#FBBF24";
inline constexpr const char* kDanger = "#EF4444";
inline constexpr const char* kInfo = "#38BDF8";
inline constexpr const char* kFavorite = "#FACC15";

// Borders
inline constexpr const char* kBorderDefault = "#1C3557";
inline constexpr const char* kBorderSubtle = "#142840";

// Effects
inline constexpr const char* kGlowBlue = "#0865F5";
inline constexpr const char* kGlowCyan = "#16C8FF";

// Every colour with its palette name, for filling "@name" placeholders in the stylesheet.
struct Swatch {
    const char* name;
    const char* hex;
};

inline constexpr Swatch kAll[] = {
    {"color-primary", kColorPrimary},
    {"color-blue", kColorBlue},
    {"color-cyan", kColorCyan},
    {"color-sky", kColorSky},
    {"color-deep-blue", kColorDeepBlue},
    {"bg-main", kBgMain},
    {"bg-deep", kBgDeep},
    {"bg-secondary", kBgSecondary},
    {"bg-panel", kBgPanel},
    {"bg-elevated", kBgElevated},
    {"bg-card", kBgCard},
    {"text-primary", kTextPrimary},
    {"text-secondary", kTextSecondary},
    {"text-muted", kTextMuted},
    {"text-disabled", kTextDisabled},
    {"success", kSuccess},
    {"warning", kWarning},
    {"danger", kDanger},
    {"info", kInfo},
    {"favorite", kFavorite},
    {"border-default", kBorderDefault},
    {"border-subtle", kBorderSubtle},
    {"glow-blue", kGlowBlue},
    {"glow-cyan", kGlowCyan},
};

}  // namespace vault::ui::palette
