#include "core/url.h"

#include <cctype>
#include <cstddef>

namespace vault::core {

std::string display_domain(const std::string& url) {
    std::string rest = url;

    // Scheme: everything up to and including "://".
    if (const std::size_t scheme = rest.find("://"); scheme != std::string::npos) {
        rest.erase(0, scheme + 3);
    }

    // The host part ends at the first '/', '?' or '#'.
    if (const std::size_t end = rest.find_first_of("/?#"); end != std::string::npos) {
        rest.erase(end);
    }

    // "user:password@host": keep only what follows the last '@'.
    if (const std::size_t at = rest.rfind('@'); at != std::string::npos) {
        rest.erase(0, at + 1);
    }

    // Port: ":8443".
    if (const std::size_t colon = rest.find(':'); colon != std::string::npos) {
        rest.erase(colon);
    }

    for (char& c : rest) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }

    if (rest.rfind("www.", 0) == 0) {  // starts with "www."
        rest.erase(0, 4);
    }
    return rest;
}

bool is_openable_web_url(const std::string& url) {
    for (const char c : url) {
        const auto u = static_cast<unsigned char>(c);
        if (u <= 0x20 || u == 0x7F) {  // spaces and control characters
            return false;
        }
    }
    std::string start = url.substr(0, 8);
    for (char& c : start) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    const bool web = start.rfind("https://", 0) == 0 || start.rfind("http://", 0) == 0;
    return web && !display_domain(url).empty();
}

}  // namespace vault::core
