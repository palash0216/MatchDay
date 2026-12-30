#include <gtest/gtest.h>
#include <jwt-cpp/traits/open-source-parsers-jsoncpp/defaults.h>

#include <chrono>
#include <string>
#include <vector>

#include "security/TokenService.hpp"

namespace matchday::security {
namespace {

using namespace std::chrono_literals;

const std::string kSecret = "0123456789abcdef0123456789abcdef-test";  // NOLINT(cert-err58-cpp)
const std::vector<std::string> kAdminRole = {"ADMIN"};                // NOLINT(cert-err58-cpp)

// Builds a token by hand, to simulate what an attacker or a buggy client sends.
// Everything is valid EXCEPT what the test changes — otherwise a test could pass
// because of a different defect (this happened: roles as a string instead of a
// list made the "wrong issuer" test pass even without the issuer check).
std::string handMadeToken(const std::string& secret, const std::string& issuer,
                          std::chrono::system_clock::time_point expiresAt,
                          const std::string& subject = "7") {
    return jwt::create()
        .set_type("JWT")
        .set_issuer(issuer)
        .set_subject(subject)
        .set_expires_at(expiresAt)
        .set_payload_claim("roles", jwt::claim(kAdminRole.begin(), kAdminRole.end()))
        .sign(jwt::algorithm::hs256{secret});
}

// Control: the hand-made token IS accepted when nothing is wrong with it
TEST(TokenService, HandMadeValidTokenIsAccepted) {
    const TokenService tokens(kSecret);
    const auto valid = handMadeToken(kSecret, "matchday", std::chrono::system_clock::now() + 1h);

    const auto claims = tokens.verify(valid);
    ASSERT_TRUE(claims.has_value());
    EXPECT_EQ(claims->roles, std::vector<Role>{Role::Admin});
}

TEST(TokenService, IssuedTokenVerifiesWithUserAndRoles) {
    const TokenService tokens(kSecret);

    const auto issued = tokens.issue(42, {Role::Admin, Role::Referee});
    const auto claims = tokens.verify(issued.token);

    ASSERT_TRUE(claims.has_value());
    EXPECT_EQ(claims->userId, 42);
    EXPECT_EQ(claims->roles, (std::vector<Role>{Role::Admin, Role::Referee}));
    EXPECT_EQ(issued.expiresIn, 1h);
    EXPECT_GT(claims->expiresAt, std::chrono::system_clock::now() + 59min);
}

// Regression: an empty role list used to become JSON null -> token rejected
TEST(TokenService, TokenWithoutRolesVerifies) {
    const TokenService tokens(kSecret);

    const auto claims = tokens.verify(tokens.issue(9, {}).token);

    ASSERT_TRUE(claims.has_value());
    EXPECT_EQ(claims->userId, 9);
    EXPECT_TRUE(claims->roles.empty());
}

TEST(TokenService, TokenHasThreePartsAndDoesNotContainTheSecret) {
    const TokenService tokens(kSecret);
    const auto token = tokens.issue(1, {}).token;

    EXPECT_EQ(std::count(token.begin(), token.end(), '.'), 2);  // header.payload.signature
    EXPECT_EQ(token.find(kSecret), std::string::npos);
}

TEST(TokenService, ShortSecretIsRefused) {
    EXPECT_THROW(TokenService("too-short"), std::invalid_argument);
    EXPECT_THROW(TokenService(std::string(31, 'x')), std::invalid_argument);
}

// Long enough, but published in .env.example: everyone could forge tokens with it
TEST(TokenService, ThePlaceholderFromEnvExampleIsRefused) {
    EXPECT_THROW(TokenService("change-me-generate-with-openssl-rand-base64-48"),
                 std::invalid_argument);
    EXPECT_NO_THROW(TokenService(std::string(32, 'x')));
}

TEST(TokenService, TokenFromAnotherSecretIsRejected) {
    const TokenService ours(kSecret);
    const TokenService theirs("a-completely-different-secret-of-32+bytes");

    EXPECT_FALSE(ours.verify(theirs.issue(1, {Role::Admin}).token).has_value());
}

TEST(TokenService, ExpiredTokenIsRejected) {
    const TokenService tokens(kSecret);
    const auto expired =
        handMadeToken(kSecret, "matchday", std::chrono::system_clock::now() - 1min);

    EXPECT_FALSE(tokens.verify(expired).has_value());
}

TEST(TokenService, WrongIssuerIsRejected) {
    const TokenService tokens(kSecret);
    const auto foreign =
        handMadeToken(kSecret, "someone-else", std::chrono::system_clock::now() + 1h);

    EXPECT_FALSE(tokens.verify(foreign).has_value());
}

// The classic JWT attack: take a real token, set "alg":"none", drop the signature.
// A server that trusts the token's own alg field would accept it.
TEST(TokenService, UnsignedAlgNoneTokenIsRejected) {
    const TokenService tokens(kSecret);
    const auto unsigned_ =
        jwt::create()
            .set_type("JWT")
            .set_issuer("matchday")
            .set_subject("1")
            .set_expires_at(std::chrono::system_clock::now() + 1h)
            .set_payload_claim("roles", jwt::claim(kAdminRole.begin(), kAdminRole.end()))
            .sign(jwt::algorithm::none{});

    EXPECT_TRUE(unsigned_.ends_with("."));  // empty signature part
    EXPECT_FALSE(tokens.verify(unsigned_).has_value());
}

// Privilege escalation attempt: swap the payload of a PLAYER token for one that
// says ADMIN, keep the old signature
TEST(TokenService, TamperedPayloadIsRejected) {
    const TokenService tokens(kSecret);
    const auto player = tokens.issue(5, {Role::Player}).token;
    const auto admin = tokens.issue(5, {Role::Admin}).token;

    const auto firstDot = player.find('.');
    const auto secondDot = player.rfind('.');
    const auto adminPayload = admin.substr(admin.find('.'), admin.rfind('.') - admin.find('.'));
    const auto forged = player.substr(0, firstDot) + adminPayload + player.substr(secondDot);

    ASSERT_NE(forged, admin);
    EXPECT_FALSE(tokens.verify(forged).has_value());
}

TEST(TokenService, GarbageAndInvalidSubjectsAreRejectedWithoutThrowing) {
    const TokenService tokens(kSecret);
    const auto future = std::chrono::system_clock::now() + 1h;

    EXPECT_FALSE(tokens.verify("").has_value());
    EXPECT_FALSE(tokens.verify("not.a.token").has_value());
    EXPECT_FALSE(tokens.verify("a.b").has_value());
    EXPECT_FALSE(tokens.verify(handMadeToken(kSecret, "matchday", future, "abc")).has_value());
    EXPECT_FALSE(tokens.verify(handMadeToken(kSecret, "matchday", future, "-3")).has_value());
}

}  // namespace
}  // namespace matchday::security
