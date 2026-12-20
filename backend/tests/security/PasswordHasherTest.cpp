#include <gtest/gtest.h>

#include <string>

#include "security/PasswordHasher.hpp"

namespace matchday::security {
namespace {

// Fast cost: the same algorithm, minimum parameters -> tests stay quick
const PasswordHasher kHasher(HashCost::Fast);  // NOLINT(cert-err58-cpp)

TEST(PasswordHasher, CorrectPasswordVerifies) {
    const auto hash = kHasher.hash("correct horse battery staple");
    EXPECT_TRUE(kHasher.verify("correct horse battery staple", hash));
}

TEST(PasswordHasher, WrongPasswordIsRejected) {
    const auto hash = kHasher.hash("correct horse battery staple");
    EXPECT_FALSE(kHasher.verify("correct horse battery stapler", hash));
    EXPECT_FALSE(kHasher.verify("", hash));
}

TEST(PasswordHasher, HashIsArgon2idAndNeverContainsThePassword) {
    const auto hash = kHasher.hash("SuperSecret-12345");
    EXPECT_TRUE(hash.starts_with("$argon2id$")) << hash;
    EXPECT_EQ(hash.find("SuperSecret"), std::string::npos);
}

// Random salt: two users with the same password get different hashes, so one
// cracked hash (or a precomputed "rainbow table") reveals nothing about the other
TEST(PasswordHasher, SamePasswordGivesDifferentHashes) {
    const auto first = kHasher.hash("same password twice");
    const auto second = kHasher.hash("same password twice");
    EXPECT_NE(first, second);
    EXPECT_TRUE(kHasher.verify("same password twice", first));
    EXPECT_TRUE(kHasher.verify("same password twice", second));
}

TEST(PasswordHasher, TamperedOrBrokenHashesAreRejectedWithoutThrowing) {
    auto hash = kHasher.hash("a perfectly fine password");
    hash.back() = hash.back() == 'A' ? 'B' : 'A';
    EXPECT_FALSE(kHasher.verify("a perfectly fine password", hash));
    EXPECT_FALSE(kHasher.verify("x", ""));
    EXPECT_FALSE(kHasher.verify("x", "not a hash at all"));
    EXPECT_FALSE(kHasher.verify("x", std::string(500, '$')));
}

TEST(PasswordHasher, UnicodePasswordsWork) {
    const auto hash = kHasher.hash("Fußball-Thüringen-2026 ⚽");
    EXPECT_TRUE(kHasher.verify("Fußball-Thüringen-2026 ⚽", hash));
    EXPECT_FALSE(kHasher.verify("Fussball-Thueringen-2026 ⚽", hash));
}

TEST(PasswordHasher, EmptyPasswordCannotBeHashed) {
    EXPECT_THROW((void)kHasher.hash(""), std::invalid_argument);
}

// A hash made with weaker parameters is still accepted, but flagged for an upgrade
TEST(PasswordHasher, WeakerHashesAreFlaggedForRehash) {
    const PasswordHasher production(HashCost::Interactive);
    const auto weak = kHasher.hash("upgrade me later please");

    EXPECT_TRUE(production.verify("upgrade me later please", weak));
    EXPECT_TRUE(production.needsRehash(weak));
    EXPECT_FALSE(kHasher.needsRehash(weak));
    EXPECT_TRUE(production.needsRehash("garbage"));
}

TEST(PasswordPolicy, AcceptsLongPasswordsWithoutCharacterRules) {
    EXPECT_FALSE(checkPasswordPolicy("correct horse battery staple").has_value());
    EXPECT_FALSE(checkPasswordPolicy("aaaaaaaaaaaa").has_value());  // NIST: length > rules
}

TEST(PasswordPolicy, RejectsTooShortTooLongAndBlank) {
    EXPECT_TRUE(checkPasswordPolicy("Sh0rt!").has_value());
    EXPECT_TRUE(checkPasswordPolicy(std::string(257, 'x')).has_value());
    EXPECT_TRUE(checkPasswordPolicy(std::string(20, ' ')).has_value());
}

}  // namespace
}  // namespace matchday::security
