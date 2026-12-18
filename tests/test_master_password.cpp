// Tests for the master password rules. All samples are synthetic.
#include <string>

#include "check.h"
#include "core/master_password.h"
#include "core/password_basics.h"
#include "core/strength.h"

using namespace vault::core;

namespace {

// Scores a sample the way the setup screen does (no lists: only patterns, length and variety),
// plus a small synthetic "common" list so a well-known password is caught.
MasterCheck check(const std::string& password, const std::string& confirm) {
    static const PasswordScorer scorer({"password123!", "letmein", "qwerty123456"}, {"correct", "horse", "battery"});
    const StrengthReport report = scorer.score(password);
    return check_master_password(password_basics(password).length, report.strength, password == confirm);
}

}  // namespace

int main() {
    // Nothing typed: nothing is met.
    MasterCheck empty = check_master_password(0, Strength::Weak, true);
    CHECK(!empty.long_enough);
    CHECK(!empty.strong_enough);
    CHECK(!empty.matches);  // two empty boxes don't count as matching
    CHECK(!empty.ready());

    // The rules on their own.
    CHECK(check_master_password(11, Strength::Excellent, true).long_enough == false);
    CHECK(check_master_password(12, Strength::Excellent, true).long_enough);
    CHECK(!check_master_password(20, Strength::Good, true).strong_enough);
    CHECK(check_master_password(20, Strength::Strong, true).strong_enough);
    CHECK(check_master_password(20, Strength::Excellent, true).ready());
    CHECK(!check_master_password(20, Strength::Excellent, false).ready());

    // Real scoring of synthetic samples.
    MasterCheck common = check("Password123!", "Password123!");  // long enough, but well known
    CHECK(common.long_enough);
    CHECK(!common.strong_enough);
    CHECK(!common.ready());

    MasterCheck shortOne = check("T7#qZ!m2", "T7#qZ!m2");  // varied but only 8 characters
    CHECK(!shortOne.long_enough);
    CHECK(!shortOne.ready());

    MasterCheck mismatch = check("Velvet-Orbit-Lantern-Quill-47", "Velvet-Orbit-Lantern-Quill-48");
    CHECK(mismatch.long_enough);
    CHECK(mismatch.strong_enough);
    CHECK(!mismatch.matches);
    CHECK(!mismatch.ready());

    MasterCheck good = check("Velvet-Orbit-Lantern-Quill-47", "Velvet-Orbit-Lantern-Quill-47");
    CHECK(good.ready());

    // Length counts characters, not bytes: 12 accented letters are 12, not 24.
    CHECK(password_basics("ééééééééééé").length == 11);

    return vault::test::result();
}
