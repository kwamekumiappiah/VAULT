#pragma once

#include <iostream>

namespace vault::test {

// Number of failed CHECKs in this test program.
inline int failures = 0;

// Call at the end of main(): prints a summary and returns the exit code for CTest.
inline int result() {
    if (failures == 0) {
        std::cout << "All checks passed\n";
        return 0;
    }
    std::cerr << failures << " check(s) failed\n";
    return 1;
}

}  // namespace vault::test

// CHECK(expr): if expr is false, print where and what failed, and count it.
// Prints the *source text* of expr, never runtime values, so a CHECK can't leak a secret.
#define CHECK(expr)                                                   \
    do {                                                              \
        if (!(expr)) {                                                \
            std::cerr << __FILE__ << ':' << __LINE__                  \
                      << ": CHECK failed: " << #expr << '\n';         \
            ++vault::test::failures;                                  \
        }                                                             \
    } while (false)
