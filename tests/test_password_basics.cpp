#include "check.h"
#include "core/password_basics.h"

using vault::core::password_basics;

int main() {
    const auto empty = password_basics("");
    CHECK(empty.length == 0);
    CHECK(!empty.uppercase && !empty.lowercase && !empty.digits && !empty.symbols);

    CHECK(password_basics("ABC").uppercase && !password_basics("ABC").lowercase);
    CHECK(password_basics("abc").lowercase && !password_basics("abc").uppercase);
    CHECK(password_basics("123").digits && !password_basics("123").symbols);
    CHECK(password_basics("!?").symbols && !password_basics("!?").digits);
    CHECK(password_basics("a b").symbols);  // a space counts as a symbol

    const auto all = password_basics("Synthetic-Pass-1");
    CHECK(all.length == 16);
    CHECK(all.uppercase && all.lowercase && all.digits && all.symbols);

    const auto accented = password_basics("\xC3\xB1" "and\xC3\xBA");  // ñandú
    CHECK(accented.length == 5);
    CHECK(accented.lowercase && accented.symbols && !accented.uppercase);

    // Estimated strength: length x log2(pool).
    CHECK(estimated_entropy_bits(password_basics("")) == 0.0);
    const double three = estimated_entropy_bits(password_basics("abc"));
    CHECK(three > 14.09 && three < 14.11);              // 3 x log2(26) = 14.10
    const double mixed = estimated_entropy_bits(password_basics("aA1!"));
    CHECK(mixed > 26.27 && mixed < 26.29);              // 4 x log2(95) = 26.28
    CHECK(estimated_entropy_bits(password_basics("Synthetic-Pass-1")) > 100.0);  // 16 x log2(95)
    CHECK(estimated_entropy_bits(password_basics("abcd")) > estimated_entropy_bits(password_basics("abc")));

    return vault::test::result();
}
