#include "core/url.h"

#include <cctype>
#include <cstddef>
#include <vector>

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

namespace {

bool is_ipv4(const std::string& host) {
    int parts = 0;
    std::size_t start = 0;
    while (true) {
        const std::size_t dot = host.find('.', start);
        const std::string part = host.substr(start, dot == std::string::npos ? std::string::npos : dot - start);
        if (part.empty() || part.size() > 3) {
            return false;
        }
        for (const char c : part) {
            if (!std::isdigit(static_cast<unsigned char>(c))) {
                return false;
            }
        }
        if (std::stoi(part) > 255) {
            return false;
        }
        ++parts;
        if (dot == std::string::npos) {
            break;
        }
        start = dot + 1;
    }
    return parts == 4;
}

bool is_letter(unsigned char c) {
    return std::isalpha(c) || c >= 0x80;  // bytes of letters outside English (UTF-8) count too
}

}  // namespace

bool has_real_host(const std::string& url) {
    return host_problem(url) == HostProblem::None;
}

HostProblem host_problem(const std::string& url) {
    const std::string host = display_domain(url);  // lower case, without "www."
    if (host == "localhost" || is_ipv4(host)) {
        return HostProblem::None;
    }
    std::vector<std::string> labels;
    std::size_t start = 0;
    while (true) {
        const std::size_t dot = host.find('.', start);
        labels.push_back(host.substr(start, dot == std::string::npos ? std::string::npos : dot - start));
        if (dot == std::string::npos) {
            break;
        }
        start = dot + 1;
    }
    if (labels.size() < 2) {
        return HostProblem::NoEnding;  // a single word, e.g. "hello"
    }
    for (const std::string& label : labels) {
        if (label.empty()) {
            return HostProblem::EmptyPart;
        }
    }
    for (const std::string& label : labels) {
        for (const char c : label) {
            const auto u = static_cast<unsigned char>(c);
            if (!is_letter(u) && !std::isdigit(u) && c != '-') {
                return HostProblem::BadCharacter;
            }
        }
    }
    for (const std::string& label : labels) {
        if (label.size() > kMaxHostPartLength) {
            return HostProblem::PartTooLong;
        }
        if (label.front() == '-' || label.back() == '-') {
            return HostProblem::DashAtEdge;
        }
    }
    const std::string& ending = labels.back();  // ".com", ".uk", ...
    if (ending.size() < 2) {
        return HostProblem::BadEnding;
    }
    for (const char c : ending) {
        if (!is_letter(static_cast<unsigned char>(c))) {
            return HostProblem::BadEnding;
        }
    }
    return HostProblem::None;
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
