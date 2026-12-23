// Item banners (W3): picking a logo's main colours. All images are made up in the test.
#include <cstdint>
#include <vector>

#include "check.h"
#include "core/banner_colours.h"

using namespace vault::core::banner;

namespace {

struct Image {
    std::vector<unsigned char> rgba;

    void add(std::size_t count, int r, int g, int b, int a = 255) {
        for (std::size_t i = 0; i < count; ++i) {
            rgba.push_back(static_cast<unsigned char>(r));
            rgba.push_back(static_cast<unsigned char>(g));
            rgba.push_back(static_cast<unsigned char>(b));
            rgba.push_back(static_cast<unsigned char>(a));
        }
    }
    [[nodiscard]] std::vector<Rgb> colours(std::size_t max = 2) const {
        return main_colours(rgba.data(), rgba.size() / 4, max);
    }
};

bool near(const Rgb& c, int r, int g, int b) {
    const auto d = [](int x, int y) { return x > y ? x - y : y - x; };
    return d(c.r, r) <= 12 && d(c.g, g) <= 12 && d(c.b, b) <= 12;
}

}  // namespace

int main() {
    // One colour (a red logo on a transparent square).
    {
        Image image;
        image.add(300, 229, 9, 20);
        image.add(700, 0, 0, 0, 0);
        const std::vector<Rgb> c = image.colours();
        CHECK(c.size() == 1 && near(c[0], 229, 9, 20));
    }

    // Two colours, the more common first.
    {
        Image image;
        image.add(200, 30, 90, 230);   // blue
        image.add(500, 240, 180, 20);  // amber
        const std::vector<Rgb> c = image.colours();
        CHECK(c.size() == 2);
        if (c.size() == 2) {
            CHECK(near(c[0], 240, 180, 20));
            CHECK(near(c[1], 30, 90, 230));
        }
        CHECK(image.colours(1).size() == 1);
        CHECK(image.colours(0).empty());
    }

    // Shades of one colour (anti-aliasing) count as one, averaged.
    {
        Image image;
        image.add(300, 88, 101, 242);
        image.add(300, 96, 110, 250);
        image.add(10, 80, 90, 230);
        const std::vector<Rgb> c = image.colours();
        CHECK(c.size() == 1 && near(c[0], 92, 105, 245));
    }

    // Black, white and grey don't count: a white-on-black logo has no banner colours.
    {
        Image image;
        image.add(400, 0, 0, 0);
        image.add(400, 255, 255, 255);
        image.add(200, 128, 130, 126);
        CHECK(image.colours().empty());
    }

    // A grey logo with a speck of colour (under 5% of what is visible): no colours.
    {
        Image image;
        image.add(980, 120, 120, 120);
        image.add(20, 255, 0, 0);
        CHECK(image.colours().empty());
    }

    // A tiny second colour (under 5% of the colourful pixels) isn't a main colour.
    {
        Image image;
        image.add(990, 255, 0, 0);
        image.add(10, 0, 0, 255);
        const std::vector<Rgb> c = image.colours();
        CHECK(c.size() == 1 && near(c[0], 255, 0, 0));
    }

    // Faint pixels (edges, shadows) are ignored.
    {
        Image image;
        image.add(500, 0, 200, 80, 60);
        image.add(100, 255, 0, 200);
        const std::vector<Rgb> c = image.colours();
        CHECK(c.size() == 1 && near(c[0], 255, 0, 200));
    }

    // Nothing to look at.
    {
        CHECK(main_colours(nullptr, 0).empty());
        Image transparent;
        transparent.add(100, 255, 0, 0, 0);
        CHECK(transparent.colours().empty());
    }

    return vault::test::result();
}
