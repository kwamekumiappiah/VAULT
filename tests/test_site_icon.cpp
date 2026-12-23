// Website icons (W2): which sites VAULT may ask, which addresses it may follow, reading icon
// links from a page, recognising image files and when to ask again. Nothing here goes online;
// all pages and addresses are made up for the test.
#include <optional>
#include <string>
#include <vector>

#include "check.h"
#include "core/site_icon.h"

using namespace vault::core::site_icon;

namespace {

bool host_is(std::string_view website, const std::string& expected) {
    const std::optional<std::string> host = icon_host(website);
    return host && *host == expected;
}

bool refused(std::string_view website) { return !icon_host(website).has_value(); }

SiteIcon icon_at(std::int64_t checked_at, bool with_png) {
    SiteIcon icon;
    icon.host = "example.com";
    icon.checked_at = checked_at;
    if (with_png) {
        icon.png = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A, 0, 0};
    }
    return icon;
}

}  // namespace

int main() {
    // --- icon_host: the domain to ask ---
    {
        CHECK(host_is("github.com", "github.com"));
        CHECK(host_is("https://github.com/login?next=/x", "github.com"));
        CHECK(host_is("HTTP://GitHub.COM", "github.com"));
        CHECK(host_is("https://www.github.com", "github.com"));  // shares github.com's icon
        CHECK(host_is("www.github.com/", "github.com"));
        CHECK(host_is("  mail.example.co.uk  ", "mail.example.co.uk"));
        CHECK(host_is("https://example.com.", "example.com"));  // trailing dot
        CHECK(host_is("https://example.com:443/", "example.com"));
        CHECK(host_is("example.com:80", "example.com"));
        CHECK(host_is("https://example.com#top", "example.com"));
        CHECK(host_is("//example.com/x", "example.com"));
        CHECK(host_is("https://xn--caf-dma.fr", "xn--caf-dma.fr"));  // an international name, ASCII form
        CHECK(host_is("www.com", "www.com"));                         // nothing left to strip to

        // Nothing to ask, or not a website.
        CHECK(refused(""));
        CHECK(refused("   "));
        CHECK(refused("github"));
        CHECK(refused("ftp://example.com"));
        CHECK(refused("file:///C:/x.html"));
        CHECK(refused("mailto:someone@example.com"));
        CHECK(refused("javascript:alert(1)"));
        CHECK(refused("https://"));
        CHECK(refused("https://.com"));
        CHECK(refused("https://example..com"));
        CHECK(refused("https://-example.com"));
        CHECK(refused("https://exa_mple.com"));
        CHECK(refused("https://caf\xC3\xA9.fr"));  // not in ASCII form
        CHECK(refused(std::string("https://") + std::string(64, 'a') + ".com"));  // a part over 63
        CHECK(refused(std::string(250, 'a') + ".com"));                          // over 253 in all

        // The user's own network: never asked.
        CHECK(refused("http://192.168.1.1"));
        CHECK(refused("https://10.0.0.1/admin"));
        CHECK(refused("http://[::1]/"));
        CHECK(refused("localhost"));
        CHECK(refused("http://localhost:3000"));
        CHECK(refused("printer.local"));
        CHECK(refused("router.lan"));
        CHECK(refused("nas.home.arpa"));
        CHECK(refused("wiki.corp"));
        CHECK(refused("app.internal"));
        CHECK(refused("site.test"));
        CHECK(refused("hidden.onion"));
        CHECK(refused("https://example.com:8443"));  // another port: usually something private

        // A user name in the address is never sent.
        CHECK(refused("https://user:pass@example.com"));
        CHECK(refused("https://user@example.com"));
        // A backslash ends the host, as in a browser: this asks evil.com, never github.com.
        CHECK(host_is("http://evil.com\\@github.com", "evil.com"));
    }

    // --- The first addresses tried ---
    {
        CHECK(favicon_url("github.com") == "https://github.com/favicon.ico");
        CHECK(home_url("github.com") == "https://github.com/");
    }

    // --- url_allowed: redirects and icon links stay on the site, over https ---
    {
        CHECK(url_allowed("github.com", "https://github.com/favicon.ico"));
        CHECK(url_allowed("github.com", "https://www.github.com/"));
        CHECK(url_allowed("github.com", "https://GITHUB.com/x"));
        CHECK(url_allowed("github.com", "https://github.com:443/x"));
        CHECK(!url_allowed("github.com", "http://github.com/"));          // not https
        CHECK(!url_allowed("github.com", "https://github.com:8443/"));    // another port
        CHECK(!url_allowed("github.com", "https://gist.github.com/"));    // another site
        CHECK(!url_allowed("github.com", "https://github.com.evil.com/"));
        CHECK(!url_allowed("github.com", "https://evilgithub.com/"));
        CHECK(!url_allowed("github.com", "https://user@github.com/"));
        CHECK(!url_allowed("github.com", "https://cdn.example.net/icon.png"));
        CHECK(!url_allowed("github.com", "github.com/favicon.ico"));      // no scheme
        CHECK(!url_allowed("", "https://github.com/"));
    }

    // --- icon_links: reading <link rel="icon"> from a home page ---
    {
        const std::string page =
            "<!doctype html><html><head>"
            "<link rel=\"stylesheet\" href=\"/style.css\">"
            "<LINK REL='shortcut icon' HREF='/favicon-32.png' TYPE='image/png'>"
            "<link rel=\"icon\" href=\"/favicon.svg\" type=\"image/svg+xml\">"
            "<link rel=\"mask-icon\" href=\"/pinned.svg\">"
            "<link rel=\"apple-touch-icon\" sizes=\"180x180\" href=\"https://www.example.com/touch.png\">"
            "<link rel=icon href=data:image/png;base64,AAAA>"
            "<link rel=\"icon\" href=\"https://cdn.other.net/icon.png\">"
            "<link rel=\"icon\" href=\"//example.com/small.ico?v=2&amp;x=1\">"
            "</head><body></body></html>";
        const std::vector<std::string> links = icon_links("example.com", page);
        CHECK(links.size() == 3);
        if (links.size() == 3) {
            CHECK(links[0] == "https://www.example.com/touch.png");  // apple-touch-icon first
            CHECK(links[1] == "https://example.com/favicon-32.png");  // then a PNG icon
            CHECK(links[2] == "https://example.com/small.ico?v=2&x=1");
        }

        // Relative addresses, http upgraded to https, against the host the page came from.
        const std::string relative =
            "<link rel=\"icon\" href=\"img/icon.ico\">"
            "<link rel=\"apple-touch-icon\" href=\"http://example.com/apple.png\">";
        const std::vector<std::string> fromWww = icon_links("example.com", relative, "www.example.com");
        CHECK(fromWww.size() == 2);
        if (fromWww.size() == 2) {
            CHECK(fromWww[0] == "https://example.com/apple.png");
            CHECK(fromWww[1] == "https://www.example.com/img/icon.ico");
        }

        // Duplicates once, at most kMaxLinks, other schemes refused.
        std::string many;
        for (int i = 0; i < 10; ++i) {
            many += "<link rel=icon href=/i" + std::to_string(i) + ".png>";
        }
        many += "<link rel=icon href=/i0.png><link rel=icon href=javascript:alert(1)>";
        CHECK(icon_links("example.com", many).size() == kMaxLinks);
        CHECK(icon_links("example.com", "<link rel=icon href=/a.png><link rel=icon href=/a.png>").size() == 1);
        CHECK(icon_links("example.com", "<link rel=icon href=\"javascript:alert(1)\">").empty());
        CHECK(icon_links("example.com", "<link rel=icon href=\"favicon.png?v=a:b\">").size() == 1);

        // The largest declared size first, whatever the order on the page.
        const std::string sized =
            "<link rel=icon href=/i16.png sizes=16x16>"
            "<link rel=icon href=/i192.png sizes=\"192x192\">"
            "<link rel=icon href=/multi.ico sizes=\"16x16 32x32 48x48\">"
            "<link rel=apple-touch-icon href=/touch.png>";
        const std::vector<std::string> bySize = icon_links("example.com", sized);
        CHECK(bySize.size() == 4);
        if (bySize.size() == 4) {
            CHECK(bySize[0] == "https://example.com/i192.png");
            CHECK(bySize[1] == "https://example.com/touch.png");  // 180 when not given
            CHECK(bySize[2] == "https://example.com/multi.ico");
            CHECK(bySize[3] == "https://example.com/i16.png");
        }
        CHECK(icon_links("example.com", "<link rel=icon href=/a.png sizes=\"x99999999999\">").size() == 1);

        // Broken or hostile pages: no crash, nothing found.
        CHECK(icon_links("example.com", "").empty());
        CHECK(icon_links("example.com", "<link").empty());
        CHECK(icon_links("example.com", "<link rel=\"icon\" href=\"/x.png").size() == 1);  // cut off: still read
        CHECK(icon_links("example.com", "<link rel=\"icon\" href=\"").empty());
        CHECK(icon_links("example.com", "<linkrel=icon href=/x.png>").empty());  // not a <link> tag
        CHECK(icon_links("example.com", "<link rel=icon>").empty());
        CHECK(icon_links("example.com", std::string(kMaxPageBytes, '<')).empty());

        // Only the first kMaxPageBytes are read.
        const std::string late = std::string(kMaxPageBytes, ' ') + "<link rel=icon href=/late.png>";
        CHECK(icon_links("example.com", late).empty());
    }

    // --- preview_image: the picture a page names for link previews (W3) ---
    {
        const std::string page =
            "<meta name=\"description\" content=\"x\">"
            "<meta name=\"twitter:image\" content=\"https://example.com/tw.jpg\">"
            "<META PROPERTY='og:image' CONTENT='/og.png?v=1&amp;s=2'>";
        CHECK(preview_image("example.com", page) == std::string("https://example.com/og.png?v=1&s=2"));
        CHECK(preview_image("example.com", "<meta property=\"og:image:secure_url\" content=\"https://www.example.com/s.jpg\">"
                                           "<meta property=\"og:image\" content=\"/o.jpg\">") ==
              std::string("https://www.example.com/s.jpg"));
        CHECK(preview_image("example.com", "<meta name=twitter:image content=/t.jpg>", "www.example.com") ==
              std::string("https://www.example.com/t.jpg"));
        // Another site's server, an SVG, inline data or nothing: no picture.
        CHECK(!preview_image("example.com", "<meta property=\"og:image\" content=\"https://cdn.other.net/a.jpg\">"));
        CHECK(!preview_image("example.com", "<meta property=\"og:image\" content=\"/a.svg\">"));
        CHECK(!preview_image("example.com", "<meta property=\"og:image\" content=\"data:image/png;base64,AA\">"));
        CHECK(!preview_image("example.com", "<meta property=\"og:image\" content=\"\">"));
        CHECK(!preview_image("example.com", "<meta property=\"og:image\">"));
        CHECK(!preview_image("example.com", ""));
        CHECK(!preview_image("example.com", "<meta"));
    }

    // --- banner_needs_fetch and is_stored_jpeg (W3) ---
    {
        const std::int64_t now = 1'800'000'000;
        CHECK(banner_needs_fetch(nullptr, now));
        SiteBanner banner;
        banner.host = "example.com";
        banner.checked_at = now - 60;
        banner.jpeg = {0xFF, 0xD8, 0xFF, 0xE0};
        CHECK(!banner_needs_fetch(&banner, now));
        banner.checked_at = now - kRefreshSeconds;
        CHECK(banner_needs_fetch(&banner, now));
        banner.jpeg.clear();
        banner.checked_at = now - 60;
        CHECK(!banner_needs_fetch(&banner, now));
        banner.checked_at = now - kRetryNoIconSeconds;
        CHECK(banner_needs_fetch(&banner, now));
        CHECK(is_stored_jpeg(Bytes{0xFF, 0xD8, 0xFF, 0xE0}));
        CHECK(!is_stored_jpeg(Bytes{}));
        CHECK(!is_stored_jpeg(Bytes{0x89, 'P', 'N', 'G'}));
    }

    // --- sniff_image: by the first bytes, never by what the site says ---
    {
        const unsigned char png[] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A, 0};
        const unsigned char ico[] = {0, 0, 1, 0, 1, 0};
        const unsigned char emptyIco[] = {0, 0, 1, 0, 0, 0};
        const unsigned char cursor[] = {0, 0, 2, 0, 1, 0};  // .cur, not an icon
        const unsigned char jpeg[] = {0xFF, 0xD8, 0xFF, 0xE0};
        const unsigned char gif[] = {'G', 'I', 'F', '8', '9', 'a'};
        const unsigned char svg[] = {'<', 's', 'v', 'g', ' ', '>'};
        CHECK(sniff_image(png, sizeof png) == ImageType::Png);
        CHECK(sniff_image(png, 7) == ImageType::None);  // cut off
        CHECK(sniff_image(ico, sizeof ico) == ImageType::Ico);
        CHECK(sniff_image(emptyIco, sizeof emptyIco) == ImageType::None);
        CHECK(sniff_image(cursor, sizeof cursor) == ImageType::None);
        CHECK(sniff_image(jpeg, sizeof jpeg) == ImageType::Jpeg);
        CHECK(sniff_image(gif, sizeof gif) == ImageType::Gif);
        CHECK(sniff_image(svg, sizeof svg) == ImageType::None);
        CHECK(sniff_image(nullptr, 0) == ImageType::None);

        CHECK(is_stored_png(Bytes(png, png + sizeof png)));
        CHECK(!is_stored_png(Bytes()));
        CHECK(!is_stored_png(Bytes(jpeg, jpeg + sizeof jpeg)));
        Bytes tooBig(png, png + sizeof png);
        tooBig.resize(kMaxStoredBytes + 1);
        CHECK(!is_stored_png(tooBig));

        // The width from a PNG's header.
        Bytes header(png, png + 8);
        const unsigned char ihdr[] = {0, 0, 0, 13, 'I', 'H', 'D', 'R', 0, 0, 0, 128, 0, 0, 0, 128};
        header.insert(header.end(), ihdr, ihdr + sizeof ihdr);
        CHECK(png_width(header) == 128);
        header[19] = 32;
        CHECK(png_width(header) == 32);
        CHECK(!png_width(Bytes(png, png + sizeof png)));  // too short to tell
    }

    // --- needs_fetch: when to ask again ---
    {
        const std::int64_t now = 1'800'000'000;
        CHECK(needs_fetch(nullptr, now));
        const SiteIcon fresh = icon_at(now - 60, true);
        CHECK(!needs_fetch(&fresh, now));
        const SiteIcon old = icon_at(now - kRefreshSeconds, true);
        CHECK(needs_fetch(&old, now));
        const SiteIcon noneRecently = icon_at(now - kRetryNoIconSeconds + 1, false);
        CHECK(!needs_fetch(&noneRecently, now));
        const SiteIcon noneLongAgo = icon_at(now - kRetryNoIconSeconds, false);
        CHECK(needs_fetch(&noneLongAgo, now));
        const SiteIcon future = icon_at(now + 3600, true);  // the clock was changed
        CHECK(needs_fetch(&future, now));
        // A fresh icon kept smaller than VAULT keeps them now (an older VAULT kept 64 px): sharper one.
        SiteIcon small = icon_at(now - 60, true);
        small.png = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A, 0, 0, 0, 13, 'I', 'H', 'D', 'R', 0, 0, 0, 64, 0, 0, 0, 64};
        CHECK(needs_fetch(&small, now));
        small.png[19] = static_cast<unsigned char>(kIconSide);
        CHECK(!needs_fetch(&small, now));
    }

    return vault::test::result();
}
