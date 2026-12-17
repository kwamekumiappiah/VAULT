#include "core/password_basics.h"

#include "core/text_rules.h"

#include <cmath>

namespace vault::core {

PasswordBasics password_basics(const std::string& password) {
    PasswordBasics basics;
    basics.length = utf8_length(password);
    for (const char c : password) {
        if (c >= 'A' && c <= 'Z') {
            basics.uppercase = true;
        } else if (c >= 'a' && c <= 'z') {
            basics.lowercase = true;
        } else if (c >= '0' && c <= '9') {
            basics.digits = true;
        } else {
            basics.symbols = true;  // includes each byte of a non-ASCII character
        }
    }
    return basics;
}

double estimated_entropy_bits(const PasswordBasics& basics) {
    int pool = 0;
    pool += basics.uppercase ? 26 : 0;
    pool += basics.lowercase ? 26 : 0;
    pool += basics.digits ? 10 : 0;
    pool += basics.symbols ? 33 : 0;
    if (basics.length == 0 || pool == 0) {
        return 0.0;
    }
    return static_cast<double>(basics.length) * std::log2(static_cast<double>(pool));
}

}  // namespace vault::core
