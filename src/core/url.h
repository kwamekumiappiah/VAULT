#pragma once

#include <cstddef>
#include <string>

namespace vault::core {

// The part of a URL worth showing in a list: just the host name, lower case.
//   "https://www.Mail.Example.com:8443/login?x=1"  ->  "mail.example.com"
// Removes the scheme ("https://"), any "user:password@" part (so credentials hidden
// in a URL are never displayed), the port, path, query, fragment and a leading "www.".
// Returns an empty string if no host can be found.
[[nodiscard]] std::string display_domain(const std::string& url);

// True only for a web address VAULT may hand to the browser: it starts with "http://" or
// "https://" (any case), has a host, and contains no spaces or control characters.
// Anything else (file:, javascript:, mailto:, a program path, ...) is refused, so an entry's
// URL can never launch something other than a web page.
[[nodiscard]] bool is_openable_web_url(const std::string& url);

// True if the URL's host looks like a real place on a network, not just a word:
// - a domain name: at least two parts separated by dots, ending in 2 or more letters
//   ("github.com", "mail.example.co.uk"; letters outside English, e.g. "café.fr", are fine);
//   each part is letters, digits or '-', not starting or ending with '-';
// - "localhost";
// - an IPv4 address of four numbers 0-255 ("192.168.1.1", e.g. a router's login page).
// "https://hello", "https://.com" and "https://example." are refused.
[[nodiscard]] bool has_real_host(const std::string& url);

// Why has_real_host() refuses a URL, so the editor can say exactly what to fix.
enum class HostProblem {
    None,
    NoEnding,      // one word, no dot: "hello"
    EmptyPart,     // two dots in a row, or a dot at the start or end: "example..com", "example."
    PartTooLong,   // a part between dots is longer than 63 characters (the internet's own limit)
    BadCharacter,  // something other than letters, digits or '-' in a part: "exa mple.com", "ex_ample.com"
    DashAtEdge,    // a part starts or ends with '-': "-example.com"
    BadEnding,     // the last part isn't 2 or more letters: "example.c", "example.123"
};
inline constexpr std::size_t kMaxHostPartLength = 63;
[[nodiscard]] HostProblem host_problem(const std::string& url);

}  // namespace vault::core
