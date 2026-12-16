#pragma once

// Shared measurements of the main window's layout, so things that must line up (the sidebar's
// Vault button and the tops of the list and detail cards; the search box and the sidebar card)
// are worked out from one set of numbers.
namespace vault::ui::layout {

inline constexpr int kEdge = 20;          // window edge to the panels, and the sidebar to the rest
inline constexpr int kGap = 16;           // between neighbouring panels
inline constexpr int kWindowButtonsTop = 8;  // minimize/maximize/close: just below the top resize zone
inline constexpr int kSearchTop = 16;     // window top to the search box (and the sidebar card)
inline constexpr int kSearchHeight = 40;
inline constexpr int kTopBarHeight = kSearchTop + kSearchHeight + 8;  // the search row
inline constexpr int kHeroHeight = 160;   // the banner strip with "My Vault", under the search row
inline constexpr int kCardsTop = kTopBarHeight + kHeroHeight;         // window y of the cards' tops

// Inside the sidebar card: its top padding, then the logo block, then the Vault button.
inline constexpr int kSidebarTopPadding = 22;
inline constexpr int kSidebarSpacing = 4;
inline constexpr int kSidebarHeader = kCardsTop - kSearchTop - kSidebarTopPadding - kSidebarSpacing;

}  // namespace vault::ui::layout
