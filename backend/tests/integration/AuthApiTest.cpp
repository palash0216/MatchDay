// POST /api/v1/auth/login (issue #63)
#include <gtest/gtest.h>

#include "ApiTestBase.hpp"
#include "security/TokenService.hpp"

namespace matchday::testing {
namespace {

using security::Role;

class AuthApiTest : public ApiTest {};

TEST_F(AuthApiTest, CorrectLoginReturnsAWorkingBearerToken) {
    const auto userId = createUser("coach@example.org", "a-long-coach-password", {Role::Coach});

    const auto response = login("coach@example.org", "a-long-coach-password");

    ASSERT_EQ(response.status, 200) << response.body;
    EXPECT_EQ(response.json["tokenType"].asString(), "Bearer");
    EXPECT_EQ(response.json["expiresIn"].asInt(), 3600);

    // The token really belongs to this user and carries the roles
    const security::TokenService tokens(kTestJwtSecret);
    const auto claims = tokens.verify(response.json["accessToken"].asString());
    ASSERT_TRUE(claims.has_value());
    EXPECT_EQ(claims->userId, userId);
    EXPECT_EQ(claims->roles, std::vector<Role>{Role::Coach});
}

TEST_F(AuthApiTest, TokenResponseMustNotBeCached) {
    createUser("anna@example.org", "a-long-anna-password");

    EXPECT_EQ(login("anna@example.org", "a-long-anna-password").cacheControl, "no-store");
}

TEST_F(AuthApiTest, EmailIsCaseInsensitive) {
    createUser("Mixed.Case@Example.org", "a-long-mixed-password");

    EXPECT_EQ(login("mixed.case@example.ORG", "a-long-mixed-password").status, 200);
}

TEST_F(AuthApiTest, WrongPasswordIs401) {
    createUser("anna@example.org", "a-long-anna-password");

    const auto response = login("anna@example.org", "a-long-anna-passwort");

    expectProblem(response, 401);
    EXPECT_FALSE(response.json.isMember("accessToken"));
}

// No user enumeration: an attacker must not learn which emails have accounts
TEST_F(AuthApiTest, UnknownEmailAndWrongPasswordLookIdentical) {
    createUser("anna@example.org", "a-long-anna-password");

    const auto wrongPassword = login("anna@example.org", "wrong-password-here");
    const auto unknownEmail = login("nobody@example.org", "wrong-password-here");

    EXPECT_EQ(wrongPassword.status, unknownEmail.status);
    EXPECT_EQ(wrongPassword.body, unknownEmail.body);
}

TEST_F(AuthApiTest, PasswordIsCaseSensitive) {
    createUser("anna@example.org", "a-long-anna-password");

    expectProblem(login("anna@example.org", "A-LONG-ANNA-PASSWORD"), 401);
}

TEST_F(AuthApiTest, InvalidLoginBodiesAre400) {
    expectProblem(api().post("/api/v1/auth/login", "not json"), 400);
    expectProblem(api().post("/api/v1/auth/login", R"({"email": "a@b.de"})"), 400);
    expectProblem(api().post("/api/v1/auth/login", R"({"password": "x"})"), 400);
    expectProblem(api().post("/api/v1/auth/login", R"({"email": "", "password": "x"})"), 400);
    expectProblem(api().post("/api/v1/auth/login", R"({"email": 1, "password": 2})"), 400);
}

}  // namespace
}  // namespace matchday::testing
