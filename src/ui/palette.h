#pragma once

// VAULT's colour palette in code. It mirrors docs/design/palette.md exactly:
// change a colour there first, then here. This file and palette.cpp are the only ones in
// src/ui/ that contain hex colours; everything else uses these names.
//
// M17: there are two sets, dark and light. The names below always hold the CURRENT set's
// colours (setTheme changes them), so code reads them at the moment it paints. The values
// written here are the dark set, which VAULT starts with.

namespace vault::ui::palette {

// Primary accents
inline const char* kColorPrimary = "#0865F5";
inline const char* kColorBlue = "#2563EB";
inline const char* kColorCyan = "#16C8FF";
inline const char* kColorSky = "#38BDF8";
inline const char* kColorDeepBlue = "#123D8C";

// Backgrounds
inline const char* kBgMain = "#050B14";
inline const char* kBgDeep = "#07111F";
inline const char* kBgSecondary = "#0B1728";
inline const char* kBgPanel = "#101F35";
inline const char* kBgElevated = "#162A45";
inline const char* kBgCard = "#1B304B";

// Typography
inline const char* kTextPrimary = "#F4F7FB";
inline const char* kTextSecondary = "#B8C7DA";
inline const char* kTextMuted = "#7E91AA";
inline const char* kTextDisabled = "#52647A";
inline const char* kTextOnAccent = "#FFFFFF";  // text and icons on a blue or red fill, in both themes

// Status
inline const char* kSuccess = "#22C55E";
inline const char* kWarning = "#FBBF24";
inline const char* kDanger = "#EF4444";
inline const char* kInfo = "#38BDF8";
inline const char* kFavorite = "#FACC15";

// Borders
inline const char* kBorderDefault = "#1C3557";
inline const char* kBorderSubtle = "#142840";

// Effects
inline const char* kGlowBlue = "#0865F5";
inline const char* kGlowCyan = "#16C8FF";

// Every colour with its palette name, for filling "@name" placeholders in the stylesheet.
// `hex` points at the name above, so it always gives the current set's colour.
struct Swatch {
    const char* name;
    const char* const* hex;
};

inline const Swatch kAll[] = {
    {"color-primary", &kColorPrimary},
    {"color-blue", &kColorBlue},
    {"color-cyan", &kColorCyan},
    {"color-sky", &kColorSky},
    {"color-deep-blue", &kColorDeepBlue},
    {"bg-main", &kBgMain},
    {"bg-deep", &kBgDeep},
    {"bg-secondary", &kBgSecondary},
    {"bg-panel", &kBgPanel},
    {"bg-elevated", &kBgElevated},
    {"bg-card", &kBgCard},
    {"text-primary", &kTextPrimary},
    {"text-secondary", &kTextSecondary},
    {"text-muted", &kTextMuted},
    {"text-disabled", &kTextDisabled},
    {"text-on-accent", &kTextOnAccent},
    {"success", &kSuccess},
    {"warning", &kWarning},
    {"danger", &kDanger},
    {"info", &kInfo},
    {"favorite", &kFavorite},
    {"border-default", &kBorderDefault},
    {"border-subtle", &kBorderSubtle},
    {"glow-blue", &kGlowBlue},
    {"glow-cyan", &kGlowCyan},
};

enum class Theme { Dark, Light };
// Switches every name above to the dark or light set. Call applyTheme (theme.h) after it.
void setTheme(Theme theme);
[[nodiscard]] Theme theme();
// Goes up by one at every switch: a widget that keeps a picture drawn in palette colours compares
// it with the number it drew at, and draws again when they differ.
[[nodiscard]] int generation();
// The palette name whose colour is `hex` in the current set (e.g. the address of kTextMuted),
// or nullptr if none: how an icon drawn in a palette colour is recoloured for the other set.
[[nodiscard]] const char* const* nameOf(const char* hex);

}  // namespace vault::ui::palette
