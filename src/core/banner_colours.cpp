#include "core/banner_colours.h"

#include <algorithm>
#include <array>

namespace vault::core::banner {

namespace {

constexpr int kMinAlpha = 128;    // fainter pixels are edges and shadows
constexpr int kDarkest = 40;      // a brightest channel below this is near-black
constexpr int kLightest = 225;    // a darkest channel above this is near-white
constexpr int kMinChroma = 40;    // brightest - darkest channel: less is grey
constexpr int kMinDistance = 90;  // two main colours must differ at least this much (sum of channels)

// Colours are counted in buckets of 16 levels per channel (4096 buckets), so near-identical
// shades (anti-aliasing, gradients) count as one; each bucket keeps the sum of its real colours
// so its average is returned, not the bucket's corner.
struct Bucket {
    std::size_t count = 0;
    std::uint64_t r = 0;
    std::uint64_t g = 0;
    std::uint64_t b = 0;

    [[nodiscard]] Rgb average() const {
        return {static_cast<std::uint8_t>(r / count), static_cast<std::uint8_t>(g / count),
                static_cast<std::uint8_t>(b / count)};
    }
};

int distance(const Rgb& a, const Rgb& b) {
    const auto d = [](int x, int y) { return x > y ? x - y : y - x; };
    return d(a.r, b.r) + d(a.g, b.g) + d(a.b, b.b);
}

}  // namespace

std::vector<Rgb> main_colours(const unsigned char* rgba, std::size_t pixels, std::size_t max) {
    std::vector<Rgb> colours;
    if (rgba == nullptr || pixels == 0 || max == 0) {
        return colours;
    }
    std::vector<Bucket> buckets(4096);
    std::size_t visible = 0;
    std::size_t colourful = 0;
    for (std::size_t i = 0; i < pixels; ++i) {
        const unsigned char* p = rgba + 4 * i;
        if (p[3] < kMinAlpha) {
            continue;
        }
        ++visible;
        const int high = std::max({p[0], p[1], p[2]});
        const int low = std::min({p[0], p[1], p[2]});
        if (high < kDarkest || low > kLightest || high - low < kMinChroma) {
            continue;
        }
        ++colourful;
        Bucket& bucket = buckets[(static_cast<std::size_t>(p[0] >> 4) << 8) | (static_cast<std::size_t>(p[1] >> 4) << 4) |
                                 static_cast<std::size_t>(p[2] >> 4)];
        ++bucket.count;
        bucket.r += p[0];
        bucket.g += p[1];
        bucket.b += p[2];
    }
    if (visible == 0 || static_cast<double>(colourful) < kMinShare * static_cast<double>(visible)) {
        return colours;
    }

    // Neighbouring buckets hold shades of one colour: merge each bucket's count with its close
    // neighbours' when ranking, so a logo's colour isn't split into many small buckets.
    std::vector<std::size_t> order;
    for (std::size_t i = 0; i < buckets.size(); ++i) {
        if (buckets[i].count > 0) {
            order.push_back(i);
        }
    }
    std::vector<std::size_t> weight(buckets.size(), 0);
    for (const std::size_t i : order) {
        const Rgb mine = buckets[i].average();
        for (const std::size_t j : order) {
            if (distance(mine, buckets[j].average()) < kMinDistance / 2) {
                weight[i] += buckets[j].count;
            }
        }
    }
    std::stable_sort(order.begin(), order.end(),
                     [&weight](std::size_t a, std::size_t b) { return weight[a] > weight[b]; });

    for (const std::size_t i : order) {
        if (colours.size() == std::min<std::size_t>(max, 2)) {
            break;
        }
        // A second colour only counts if it is common enough to be part of the logo.
        if (!colours.empty() && static_cast<double>(weight[i]) < kMinShare * static_cast<double>(colourful)) {
            break;
        }
        const Rgb candidate = buckets[i].average();
        const bool distinct = std::all_of(colours.begin(), colours.end(),
                                          [&candidate](const Rgb& c) { return distance(c, candidate) >= kMinDistance; });
        if (distinct) {
            colours.push_back(candidate);
        }
    }
    return colours;
}

}  // namespace vault::core::banner
