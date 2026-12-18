#pragma once

#include <cstddef>

#include "core/password_generator.h"

namespace vault::core {

// The rules a new master password must meet before a vault can be created (M13 setup screen).
// They never see the password itself: only its length, its strength (from PasswordScorer) and
// whether the two boxes match. The screen works these out and wipes its copies straight away.

inline constexpr std::size_t kMinMasterLength = 12;
inline constexpr Strength kMinMasterStrength = Strength::Strong;  // 60+ bits

struct MasterCheck {
    bool long_enough = false;    // at least kMinMasterLength characters
    bool strong_enough = false;  // at least kMinMasterStrength
    bool matches = false;        // the confirm box holds the same password (and isn't empty)

    [[nodiscard]] bool ready() const { return long_enough && strong_enough && matches; }
};

// `length`: characters (not bytes) in the password; `confirm_matches`: both boxes are equal.
[[nodiscard]] MasterCheck check_master_password(std::size_t length, Strength strength, bool confirm_matches);

}  // namespace vault::core
