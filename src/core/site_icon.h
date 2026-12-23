#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Website icons (W2): the rules for which sites VAULT may ask for an icon, and how; the
// downloading itself is in the UI (Qt Network, ui/services/site_icon_service).
//
// Privacy rules these functions keep:
//   - only the credential's own site is contacted (never an icon service run by someone else),
//     and only its domain is sent: no path, user name or anything else from the credential;
//   - https only, on the default port;
//   - never an IP address, `localhost`, a name without a dot or one of the private names
//     (.local, .lan, .home.arpa, ...), so VAULT never probes the home or office network;
//   - redirects only to the same site or its `www.` twin.
//
// Everything here treats its input as hostile (a page or an address someone else wrote): it
// never reads past the end and answers "no" to anything it doesn't understand.
namespace vault::core::site_icon {

using Bytes = std::vector<unsigned char>;

// Limits.
inline constexpr std::size_t kMaxIconBytes = 128 * 1024;  // a downloaded icon file
inline constexpr std::size_t kMaxPageBytes = 256 * 1024;  // the part of a home page that is read
inline constexpr std::size_t kMaxStoredBytes = 48 * 1024; // the cleaned PNG kept in the vault
inline constexpr int kIconSide = 128;                     // px: icons are kept this size (sharp up to 2x screens)
inline constexpr int kGoodSide = 96;                      // px: a source this large is good enough to stop looking
inline constexpr int kMaxRedirects = 3;
// W3: a site's preview picture (og:image), used as the detail card's banner.
inline constexpr std::size_t kMaxPreviewBytes = 1536 * 1024;  // a downloaded preview picture
inline constexpr std::size_t kMaxStoredBannerBytes = 60 * 1024;  // the JPEG kept in the vault
inline constexpr int kBannerWidth = 640;                       // px: banners are kept this size
inline constexpr int kBannerHeight = 336;
inline constexpr int kMinPreviewWidth = 300;                  // px: a smaller picture isn't used
inline constexpr std::size_t kMaxLinks = 4;               // icon links tried from one page
inline constexpr std::size_t kMaxHostLength = 253;
inline constexpr std::int64_t kRetryNoIconSeconds = 30LL * 24 * 60 * 60;  // a site without an icon
// An icon VAULT has is checked again once a day (a site may change its logo): a changed one
// replaces the old one, and a failed check keeps the old one.
inline constexpr std::int64_t kRefreshSeconds = 24LL * 60 * 60;

// One site's icon as kept in the vault. `png` empty = the site answered but had no usable icon
// (asked again after kRetryNoIconSeconds). `checked_at` is in seconds since 1970 (UTC).
struct SiteIcon {
    std::string host;
    std::int64_t checked_at = 0;
    Bytes png;  // kIconSide x kIconSide, made by VAULT itself (never the file the site sent)
};

// The host to ask for an icon, from what a credential's Website field holds, or nothing if VAULT
// must not ask (empty, not http(s), an IP address, a private name, ...). Lower case, without a
// leading "www." (github.com and www.github.com share one icon) and without a trailing dot.
// Only plain ASCII names (international ones in their xn-- form) are accepted.
[[nodiscard]] std::optional<std::string> icon_host(std::string_view website);

// The two addresses tried first: https://<host>/favicon.ico and the home page https://<host>/.
[[nodiscard]] std::string favicon_url(std::string_view host);
[[nodiscard]] std::string home_url(std::string_view host);

// True if `url` is an address VAULT may fetch for `host`: https, default port, and its host is
// `host` or www.`host`. Used for redirects and for icon links found in a page.
[[nodiscard]] bool url_allowed(std::string_view host, std::string_view url);

// The icon addresses a home page names in its <link rel="...icon..."> tags, best first: the
// largest declared size (sizes="144x144"; an apple-touch-icon without one counts as 180), then
// PNG before other types, made absolute against
// https://<page_host>/ (the host the page really came from, e.g. www.<host> after a redirect;
// empty = `host`), only those url_allowed(host, ...) accepts, at most kMaxLinks, without SVG
// (which can hold code) or inline data: images. `html` is read up to kMaxPageBytes.
[[nodiscard]] std::vector<std::string> icon_links(std::string_view host, std::string_view html,
                                                  std::string_view page_host = {});

// The preview picture a home page names for link previews (<meta property="og:image">, or
// og:image:secure_url, or name="twitter:image"), made absolute against https://<page_host>/ and
// only if url_allowed(host, ...) accepts it (the site itself or its www. twin); nothing otherwise.
[[nodiscard]] std::optional<std::string> preview_image(std::string_view host, std::string_view html,
                                                       std::string_view page_host = {});

// W3: one site's banner as kept in the vault. jpeg empty = the site had no usable preview
// picture (asked again after kRetryNoIconSeconds).
struct SiteBanner {
    std::string host;
    std::int64_t checked_at = 0;
    Bytes jpeg;  // kBannerWidth x kBannerHeight, made by VAULT itself
};

// True if a JPEG kept in the vault looks like one VAULT made: not empty, at most
// kMaxStoredBannerBytes, starting with the JPEG signature.
[[nodiscard]] bool is_stored_jpeg(const Bytes& jpeg);

// needs_fetch for a banner: nothing stored, or due (daily when there is one, 30 days when none).
[[nodiscard]] bool banner_needs_fetch(const SiteBanner* stored, std::int64_t now);

// The image types VAULT accepts, recognised by their first bytes (never by what the site says
// the file is).
enum class ImageType { None, Png, Ico, Jpeg, Gif };
[[nodiscard]] ImageType sniff_image(const unsigned char* data, std::size_t size);

// The width a PNG says it has (its IHDR header), or nothing if it is too short to tell.
[[nodiscard]] std::optional<int> png_width(const Bytes& png);

// True if a PNG kept in the vault looks like one VAULT made: not empty, at most kMaxStoredBytes,
// starting with the PNG signature.
[[nodiscard]] bool is_stored_png(const Bytes& png);

// Whether VAULT should ask `stored`'s site again at time `now`: always when there is nothing
// stored; after kRetryNoIconSeconds when the site had no icon; after kRefreshSeconds when it had
// one; at once when the stored icon is smaller than kIconSide (kept by an older VAULT). A `checked_at` in the future (the clock was changed) counts as due.
[[nodiscard]] bool needs_fetch(const SiteIcon* stored, std::int64_t now);

}  // namespace vault::core::site_icon
