#include "core/master_password.h"

namespace vault::core {

MasterCheck check_master_password(std::size_t length, Strength strength, bool confirm_matches) {
    MasterCheck check;
    check.long_enough = length >= kMinMasterLength;
    check.strong_enough = static_cast<int>(strength) >= static_cast<int>(kMinMasterStrength);
    check.matches = length > 0 && confirm_matches;  // two empty boxes don't "match"
    return check;
}

}  // namespace vault::core
