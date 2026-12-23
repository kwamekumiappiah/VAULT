#include "ui/palette.h"

namespace vault::ui::palette {

namespace {

// Each name with its dark and light colour (docs/design/palette.md). Pairs that share a colour
// in the dark set (primary and glow-blue, sky and info, cyan and glow-cyan) share it in the light
// set too, so an icon drawn in one of them is recoloured the same either way.
struct Pair {
    const char** name;
    const char* dark;
    const char* light;
};

const Pair kPairs[] = {
    {&kTextOnAccent, "#FFFFFF", "#FFFFFF"},  // first: white is found as this, not as a light background
    {&kColorPrimary, "#0865F5", "#0865F5"},
    {&kColorBlue, "#2563EB", "#2563EB"},
    {&kColorCyan, "#16C8FF", "#0891B2"},
    {&kColorSky, "#38BDF8", "#0284C7"},
    {&kColorDeepBlue, "#123D8C", "#DBEAFE"},
    {&kBgMain, "#050B14", "#F3F6FB"},
    {&kBgDeep, "#07111F", "#E9EFF7"},
    {&kBgSecondary, "#0B1728", "#FFFFFF"},
    {&kBgPanel, "#101F35", "#FFFFFF"},
    {&kBgElevated, "#162A45", "#EEF3FA"},
    {&kBgCard, "#1B304B", "#E4ECF6"},
    {&kTextPrimary, "#F4F7FB", "#0B1728"},
    {&kTextSecondary, "#B8C7DA", "#334155"},
    {&kTextMuted, "#7E91AA", "#64748B"},
    {&kTextDisabled, "#52647A", "#A0AEC0"},
    {&kSuccess, "#22C55E", "#16A34A"},
    {&kWarning, "#FBBF24", "#D97706"},
    {&kDanger, "#EF4444", "#DC2626"},
    {&kInfo, "#38BDF8", "#0284C7"},
    {&kFavorite, "#FACC15", "#EAB308"},
    {&kBorderDefault, "#1C3557", "#CBD5E1"},
    {&kBorderSubtle, "#142840", "#E2E8F0"},
    {&kGlowBlue, "#0865F5", "#0865F5"},
    {&kGlowCyan, "#16C8FF", "#0891B2"},
};

Theme current = Theme::Dark;
int switches = 0;

bool same_hex(const char* a, const char* b) {
    // Case doesn't matter: QColor::name() writes lower case, the palette upper case.
    for (; *a != '\0' && *b != '\0'; ++a, ++b) {
        const char x = (*a >= 'A' && *a <= 'Z') ? static_cast<char>(*a - 'A' + 'a') : *a;
        const char y = (*b >= 'A' && *b <= 'Z') ? static_cast<char>(*b - 'A' + 'a') : *b;
        if (x != y) {
            return false;
        }
    }
    return *a == *b;
}

}  // namespace

void setTheme(Theme theme) {
    current = theme;
    ++switches;
    for (const Pair& pair : kPairs) {
        *pair.name = theme == Theme::Light ? pair.light : pair.dark;
    }
}

Theme theme() { return current; }

int generation() { return switches; }

const char* const* nameOf(const char* hex) {
    for (const Pair& pair : kPairs) {
        if (same_hex(*pair.name, hex)) {
            return pair.name;
        }
    }
    return nullptr;
}

}  // namespace vault::ui::palette
