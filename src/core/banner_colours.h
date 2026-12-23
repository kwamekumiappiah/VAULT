#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

// Item banners (W3): the main colours of a site's logo, for the soft banner behind the detail
// card's header. Plain arithmetic on pixels; the drawing is in the UI (ui/widgets/banner_header).
namespace vault::core::banner {

struct Rgb {
    std::uint8_t r = 0;
    std::uint8_t g = 0;
    std::uint8_t b = 0;
};

// The logo's main colours, most common first, at most `max` of them (and at most 2 that differ
// clearly). `rgba` holds `pixels` pixels of 4 bytes each (red, green, blue, alpha; not
// premultiplied). Only clearly visible, colourful pixels count: transparent, near-black,
// near-white and grey ones are skipped. Empty if fewer than kMinShare of the visible pixels are
// colourful (a black, white or grey logo): the banner then uses the letter tile's colour.
inline constexpr double kMinShare = 0.05;
[[nodiscard]] std::vector<Rgb> main_colours(const unsigned char* rgba, std::size_t pixels, std::size_t max = 2);

}  // namespace vault::core::banner
