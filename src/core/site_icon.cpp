#include "core/site_icon.h"

#include <algorithm>
#include <array>

namespace vault::core::site_icon {

namespace {

// Top-level names that never belong to a public website: local networks, reserved test names
// and Tor. VAULT never asks these for anything.
constexpr std::array<std::string_view, 12> kPrivateSuffixes = {
    "localhost", "local", "localdomain", "lan", "internal", "intranet",
    "corp",      "home",  "arpa",        "test", "invalid", "onion",
};

bool is_space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; }
bool is_digit(char c) { return c >= '0' && c <= '9'; }
bool is_lower(char c) { return c >= 'a' && c <= 'z'; }
bool is_letter(char c) { return is_lower(c) || (c >= 'A' && c <= 'Z'); }
char to_lower(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }

std::string lower(std::string_view text) {
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(), to_lower);
    return out;
}

std::string_view trim(std::string_view text) {
    while (!text.empty() && is_space(text.front())) {
        text.remove_prefix(1);
    }
    while (!text.empty() && is_space(text.back())) {
        text.remove_suffix(1);
    }
    return text;
}

bool starts_with(std::string_view text, std::string_view prefix) {
    return text.size() >= prefix.size() && text.substr(0, prefix.size()) == prefix;
}

// The parts of an address VAULT cares about.
struct Url {
    std::string scheme;  // lower case; empty if the text had none ("github.com/login")
    std::string host;    // lower case, as written (trailing dot kept)
    int port = 0;        // 0 = none written
    bool has_user = false;
};

// Splits an address into scheme, host and port. Nothing for anything it doesn't understand: an
// IPv6 address, a port that isn't a number, a scheme without "//" (mailto:, javascript:), ...
std::optional<Url> parse_url(std::string_view text) {
    text = trim(text);
    Url url;
    const std::size_t separator = text.find("://");
    if (separator != std::string_view::npos) {
        const std::string_view scheme = text.substr(0, separator);
        if (scheme.empty() || !std::all_of(scheme.begin(), scheme.end(), is_letter)) {
            return std::nullopt;
        }
        url.scheme = lower(scheme);
        text.remove_prefix(separator + 3);
    } else if (starts_with(text, "//")) {
        text.remove_prefix(2);
    } else {
        // "mailto:me@x.com" or "javascript:..." : letters, then a colon, before any dot or slash.
        const std::size_t colon = text.find(':');
        if (colon != std::string_view::npos) {
            const std::string_view before = text.substr(0, colon);
            if (!before.empty() && std::all_of(before.begin(), before.end(), is_letter)) {
                const std::string_view after = text.substr(colon + 1);
                if (after.empty() || !is_digit(after.front())) {
                    return std::nullopt;  // a scheme, not a port
                }
            }
        }
    }
    const std::size_t end = text.find_first_of("/?#\\");
    std::string_view authority = text.substr(0, end);
    const std::size_t at = authority.rfind('@');
    if (at != std::string_view::npos) {
        url.has_user = true;
        authority.remove_prefix(at + 1);
    }
    if (authority.find('[') != std::string_view::npos) {
        return std::nullopt;  // an IPv6 address
    }
    const std::size_t colon = authority.rfind(':');
    if (colon != std::string_view::npos) {
        const std::string_view port = authority.substr(colon + 1);
        if (port.empty() || port.size() > 5 || !std::all_of(port.begin(), port.end(), is_digit)) {
            return std::nullopt;
        }
        url.port = std::stoi(std::string(port));
        if (url.port == 0 || url.port > 65535) {
            return std::nullopt;
        }
        authority = authority.substr(0, colon);
    }
    url.host = lower(authority);
    return url;
}

// `host` without one trailing dot, if it is a public DNS name VAULT may contact: ASCII labels of
// 1..63 letters, digits and hyphens (not at either end), at least two of them, at most 253
// characters, ending in a name that starts with a letter (so never an IPv4 address) and isn't
// one of kPrivateSuffixes.
std::optional<std::string> public_host(std::string host) {
    if (!host.empty() && host.back() == '.') {
        host.pop_back();
    }
    if (host.empty() || host.size() > kMaxHostLength) {
        return std::nullopt;
    }
    std::size_t labels = 0;
    std::size_t start = 0;
    std::string_view last;
    const std::string_view view(host);
    while (start <= view.size()) {
        const std::size_t dot = view.find('.', start);
        const std::string_view label = view.substr(start, dot == std::string_view::npos ? std::string_view::npos
                                                                                          : dot - start);
        if (label.empty() || label.size() > 63 || label.front() == '-' || label.back() == '-') {
            return std::nullopt;
        }
        for (const char c : label) {
            if (!is_lower(c) && !is_digit(c) && c != '-') {
                return std::nullopt;  // also refuses anything that isn't ASCII
            }
        }
        ++labels;
        last = label;
        if (dot == std::string_view::npos) {
            break;
        }
        start = dot + 1;
    }
    if (labels < 2 || !is_lower(last.front())) {
        return std::nullopt;
    }
    if (std::find(kPrivateSuffixes.begin(), kPrivateSuffixes.end(), last) != kPrivateSuffixes.end()) {
        return std::nullopt;
    }
    return host;
}

// The host without one leading "www." (if something with a dot is left).
std::string without_www(std::string host) {
    if (starts_with(host, "www.") && host.find('.', 4) != std::string::npos) {
        host.erase(0, 4);
    }
    return host;
}

// --- <link> tags ---

// One attribute of a tag: name in lower case, value as written (quotes removed).
struct Attribute {
    std::string name;
    std::string value;
};

// The attributes of one tag's text (what lies between "<link" and ">").
std::vector<Attribute> attributes_of(std::string_view tag) {
    std::vector<Attribute> out;
    std::size_t i = 0;
    while (i < tag.size() && out.size() < 32) {
        while (i < tag.size() && (is_space(tag[i]) || tag[i] == '/')) {
            ++i;
        }
        const std::size_t name_start = i;
        while (i < tag.size() && !is_space(tag[i]) && tag[i] != '=' && tag[i] != '/') {
            ++i;
        }
        if (i == name_start) {
            break;
        }
        Attribute attribute;
        attribute.name = lower(tag.substr(name_start, i - name_start));
        while (i < tag.size() && is_space(tag[i])) {
            ++i;
        }
        if (i < tag.size() && tag[i] == '=') {
            ++i;
            while (i < tag.size() && is_space(tag[i])) {
                ++i;
            }
            if (i < tag.size() && (tag[i] == '"' || tag[i] == '\'')) {
                const char quote = tag[i++];
                const std::size_t close = tag.find(quote, i);
                const std::size_t stop = close == std::string_view::npos ? tag.size() : close;
                attribute.value = std::string(tag.substr(i, stop - i));
                i = close == std::string_view::npos ? tag.size() : close + 1;
            } else {
                const std::size_t value_start = i;
                while (i < tag.size() && !is_space(tag[i])) {
                    ++i;
                }
                attribute.value = std::string(tag.substr(value_start, i - value_start));
            }
        }
        out.push_back(std::move(attribute));
    }
    return out;
}

// The space-separated words of a rel="..." value, in lower case.
std::vector<std::string> words_of(std::string_view text) {
    std::vector<std::string> words;
    std::size_t i = 0;
    while (i < text.size()) {
        while (i < text.size() && is_space(text[i])) {
            ++i;
        }
        const std::size_t start = i;
        while (i < text.size() && !is_space(text[i])) {
            ++i;
        }
        if (i > start) {
            words.push_back(lower(text.substr(start, i - start)));
        }
    }
    return words;
}

// "&amp;" -> "&": the only entity that turns up in icon addresses.
std::string unescape_amp(std::string text) {
    for (std::size_t at = text.find("&amp;"); at != std::string::npos; at = text.find("&amp;", at + 1)) {
        text.replace(at, 5, "&");
    }
    return text;
}

// The largest square size in a sizes="16x16 32x32" value (at most 1024), or 0 if none is given.
int largest_size(std::string_view sizes) {
    int best = 0;
    for (const std::string& item : words_of(sizes)) {
        const std::size_t x = item.find('x');
        if (x == std::string::npos || x == 0 || x > 4 || !std::all_of(item.begin(), item.begin() + static_cast<std::ptrdiff_t>(x), is_digit)) {
            continue;
        }
        best = std::max(best, std::min(1024, std::stoi(item.substr(0, x))));
    }
    return best;
}

// The path part of an address in lower case, without ?query or #fragment.
std::string path_of(std::string_view href) {
    return lower(href.substr(0, href.find_first_of("?#")));
}

// `href` as an absolute https address against https://<base>/, or nothing (another scheme).
std::optional<std::string> absolute(std::string_view base, std::string href) {
    if (starts_with(href, "//")) {
        return "https:" + href;
    }
    const std::string low = lower(href);
    if (starts_with(low, "https://")) {
        return href;
    }
    if (starts_with(low, "http://")) {
        return "https://" + href.substr(7);  // VAULT only ever connects over https
    }
    const std::size_t colon = href.find(':');
    const std::size_t slash = href.find_first_of("/?#");
    if (colon != std::string::npos && (slash == std::string::npos || colon < slash)) {
        return std::nullopt;  // data:, javascript:, ftp:, ...
    }
    if (starts_with(href, "/")) {
        return "https://" + std::string(base) + href;
    }
    return "https://" + std::string(base) + "/" + href;
}

}  // namespace

std::optional<std::string> icon_host(std::string_view website) {
    const std::optional<Url> url = parse_url(website);
    if (!url || url->has_user) {
        return std::nullopt;
    }
    if (!url->scheme.empty() && url->scheme != "http" && url->scheme != "https") {
        return std::nullopt;
    }
    if (url->port != 0 && url->port != 80 && url->port != 443) {
        return std::nullopt;  // a site on another port is usually something private
    }
    std::optional<std::string> host = public_host(url->host);
    if (!host) {
        return std::nullopt;
    }
    return without_www(std::move(*host));
}

std::string favicon_url(std::string_view host) { return "https://" + std::string(host) + "/favicon.ico"; }

std::string home_url(std::string_view host) { return "https://" + std::string(host) + "/"; }

bool url_allowed(std::string_view host, std::string_view text) {
    if (host.empty()) {
        return false;
    }
    const std::optional<Url> url = parse_url(text);
    if (!url || url->has_user || url->scheme != "https" || (url->port != 0 && url->port != 443)) {
        return false;
    }
    const std::optional<std::string> target = public_host(url->host);
    return target && (*target == host || *target == "www." + std::string(host));
}

std::vector<std::string> icon_links(std::string_view host, std::string_view html, std::string_view page_host) {
    if (page_host.empty()) {
        page_host = host;
    }
    html = html.substr(0, std::min(html.size(), kMaxPageBytes));
    const std::string low = lower(html);

    struct Found {
        int size;  // the declared size, larger = better
        int rank;  // then: lower = better (PNG first)
        std::string url;
    };
    std::vector<Found> found;
    std::size_t at = 0;
    while ((at = low.find("<link", at)) != std::string::npos) {
        const std::size_t body = at + 5;
        if (body >= low.size() || !(is_space(low[body]) || low[body] == '/')) {
            at = body;
            continue;
        }
        const std::size_t close = low.find('>', body);
        const std::size_t stop = close == std::string::npos ? low.size() : close;
        const std::vector<Attribute> attributes = attributes_of(html.substr(body, stop - body));
        at = stop;

        std::vector<std::string> rel;
        std::string href;
        std::string type;
        std::string sizes;
        for (const Attribute& attribute : attributes) {
            if (attribute.name == "rel") {
                rel = words_of(attribute.value);
            } else if (attribute.name == "href") {
                href = std::string(trim(attribute.value));
            } else if (attribute.name == "type") {
                type = lower(attribute.value);
            } else if (attribute.name == "sizes") {
                sizes = lower(attribute.value);
            }
        }
        const auto has = [&rel](std::string_view word) {
            return std::find(rel.begin(), rel.end(), word) != rel.end();
        };
        int rank = -1;
        int size = largest_size(sizes);
        const std::string href_path = path_of(href);
        const bool png = type.find("png") != std::string::npos ||
                         (href_path.size() >= 4 && href_path.compare(href_path.size() - 4, 4, ".png") == 0);
        if (has("apple-touch-icon") || has("apple-touch-icon-precomposed")) {
            rank = 0;
            size = size > 0 ? size : 180;  // Apple's own size when none is given
        } else if (has("icon")) {
            rank = png ? 1 : 2;
        }
        if (rank < 0 || href.empty() || type.find("svg") != std::string::npos) {
            continue;
        }
        href = unescape_amp(std::move(href));
        if (starts_with(lower(href), "data:")) {
            continue;
        }
        const std::string path = path_of(href);
        if (path.size() >= 4 && path.compare(path.size() - 4, 4, ".svg") == 0) {
            continue;
        }
        std::optional<std::string> url = absolute(page_host, std::move(href));
        if (!url || !url_allowed(host, *url)) {
            continue;
        }
        found.push_back({size, rank, std::move(*url)});
    }

    std::stable_sort(found.begin(), found.end(), [](const Found& a, const Found& b) {
        return a.size != b.size ? a.size > b.size : a.rank < b.rank;
    });
    std::vector<std::string> links;
    for (Found& item : found) {
        if (links.size() == kMaxLinks) {
            break;
        }
        if (std::find(links.begin(), links.end(), item.url) == links.end()) {
            links.push_back(std::move(item.url));
        }
    }
    return links;
}

std::optional<std::string> preview_image(std::string_view host, std::string_view html, std::string_view page_host) {
    if (page_host.empty()) {
        page_host = host;
    }
    html = html.substr(0, std::min(html.size(), kMaxPageBytes));
    const std::string low = lower(html);
    // Best first: og:image:secure_url, og:image, twitter:image.
    std::optional<std::string> found[3];
    std::size_t at = 0;
    while ((at = low.find("<meta", at)) != std::string::npos) {
        const std::size_t body = at + 5;
        if (body >= low.size() || !(is_space(low[body]) || low[body] == '/')) {
            at = body;
            continue;
        }
        const std::size_t close = low.find('>', body);
        const std::size_t stop = close == std::string::npos ? low.size() : close;
        const std::vector<Attribute> attributes = attributes_of(html.substr(body, stop - body));
        at = stop;
        std::string name;
        std::string content;
        for (const Attribute& attribute : attributes) {
            if (attribute.name == "property" || attribute.name == "name") {
                name = lower(trim(attribute.value));
            } else if (attribute.name == "content") {
                content = std::string(trim(attribute.value));
            }
        }
        int slot = -1;
        if (name == "og:image:secure_url") {
            slot = 0;
        } else if (name == "og:image" || name == "og:image:url") {
            slot = 1;
        } else if (name == "twitter:image" || name == "twitter:image:src") {
            slot = 2;
        }
        if (slot < 0 || content.empty() || found[slot]) {
            continue;
        }
        content = unescape_amp(std::move(content));
        if (starts_with(lower(content), "data:")) {
            continue;
        }
        const std::string path = path_of(content);
        if (path.size() >= 4 && path.compare(path.size() - 4, 4, ".svg") == 0) {
            continue;
        }
        std::optional<std::string> url = absolute(page_host, std::move(content));
        if (url && url_allowed(host, *url)) {
            found[slot] = std::move(url);
        }
    }
    for (std::optional<std::string>& url : found) {
        if (url) {
            return url;
        }
    }
    return std::nullopt;
}

bool is_stored_jpeg(const Bytes& jpeg) {
    return !jpeg.empty() && jpeg.size() <= kMaxStoredBannerBytes &&
           sniff_image(jpeg.data(), jpeg.size()) == ImageType::Jpeg;
}

bool banner_needs_fetch(const SiteBanner* stored, std::int64_t now) {
    if (stored == nullptr || stored->checked_at > now) {
        return true;
    }
    const std::int64_t age = now - stored->checked_at;
    return age >= (stored->jpeg.empty() ? kRetryNoIconSeconds : kRefreshSeconds);
}

ImageType sniff_image(const unsigned char* data, std::size_t size) {
    if (data == nullptr) {
        return ImageType::None;
    }
    constexpr std::array<unsigned char, 8> kPng = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    if (size >= kPng.size() && std::equal(kPng.begin(), kPng.end(), data)) {
        return ImageType::Png;
    }
    // ICO: reserved 0, type 1, then the number of images (at least one).
    if (size >= 6 && data[0] == 0 && data[1] == 0 && data[2] == 1 && data[3] == 0 && (data[4] != 0 || data[5] != 0)) {
        return ImageType::Ico;
    }
    if (size >= 3 && data[0] == 0xFF && data[1] == 0xD8 && data[2] == 0xFF) {
        return ImageType::Jpeg;
    }
    if (size >= 6 && data[0] == 'G' && data[1] == 'I' && data[2] == 'F' && data[3] == '8' &&
        (data[4] == '7' || data[4] == '9') && data[5] == 'a') {
        return ImageType::Gif;
    }
    return ImageType::None;
}

std::optional<int> png_width(const Bytes& png) {
    // Signature (8) + chunk length (4) + "IHDR" (4) + width (4, big-endian).
    if (png.size() < 24 || sniff_image(png.data(), png.size()) != ImageType::Png || png[12] != 'I' || png[13] != 'H' ||
        png[14] != 'D' || png[15] != 'R') {
        return std::nullopt;
    }
    const std::uint32_t width = (static_cast<std::uint32_t>(png[16]) << 24) | (static_cast<std::uint32_t>(png[17]) << 16) |
                                (static_cast<std::uint32_t>(png[18]) << 8) | static_cast<std::uint32_t>(png[19]);
    return width > 100000 ? std::nullopt : std::optional<int>(static_cast<int>(width));
}

bool is_stored_png(const Bytes& png) {
    return !png.empty() && png.size() <= kMaxStoredBytes && sniff_image(png.data(), png.size()) == ImageType::Png;
}

bool needs_fetch(const SiteIcon* stored, std::int64_t now) {
    if (stored == nullptr || stored->checked_at > now) {
        return true;
    }
    if (const std::optional<int> width = png_width(stored->png); width && *width < kIconSide) {
        return true;  // kept smaller than VAULT keeps them now: fetch a sharper one
    }
    const std::int64_t age = now - stored->checked_at;
    return age >= (stored->png.empty() ? kRetryNoIconSeconds : kRefreshSeconds);
}

}  // namespace vault::core::site_icon
