#pragma once

// VAULT's type scale, from docs/design/typography.md: the one place font families,
// sizes and weights are defined. The stylesheet refers to them by name
// (font-size: @size-caption; font-weight: @weight-caption), like palette.h for colours.
//
// The values were measured from docs/design/reference/vault-main.png: each text's ink
// width, height and stroke density, matched against Inter at every size and weight.
// Sizes are in px, which Qt scales with the Windows display setting (125%, 150%, ...).

namespace vault::ui::type {

constexpr const char* kFamilyUi = "Inter";             // everything
constexpr const char* kFamilyMono = "JetBrains Mono";  // passwords, technical text

struct Level {
    const char* name;  // used as @size-<name> and @weight-<name> in the stylesheet
    int px;
    int weight;  // 400 Regular, 500 Medium, 600 Semibold, 700 Bold
};

constexpr Level kTitle{"title", 32, 600};            // main page title ("My Vault")
constexpr Level kSection{"section", 24, 600};        // section title (entry title in the detail panel)
constexpr Level kCard{"card", 18, 600};              // card and dialog titles ("Vault Health")
constexpr Level kLead{"lead", 17, 400};              // page subtitle ("Welcome back.")
constexpr Level kSubsection{"subsection", 16, 500};  // subsections (unlock card heading)
constexpr Level kSubtitle{"subtitle", 15, 400};      // "Password Manager" under the wordmark
constexpr Level kNav{"nav", 15, 500};                // sidebar rows, tabs
constexpr Level kItem{"item", 15, 600};              // list row titles ("Netflix")
constexpr Level kBody{"body", 14, 500};              // body text and values (the app's default)
constexpr Level kSecondary{"secondary", 13, 400};    // field labels, domains, footers (light grey)
constexpr Level kLabel{"label", 13, 600};            // buttons, count badges, chips
constexpr Level kCaption{"caption", 12, 500};        // hints, tooltips, "Unlocked at", shortcut hints

constexpr Level kAll[] = {kTitle, kSection, kCard, kLead, kSubsection, kSubtitle,
                          kNav, kItem, kBody, kSecondary, kLabel, kCaption};

}  // namespace vault::ui::type
