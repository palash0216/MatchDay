// Authentication filter + role checks (issue #64): 401 vs 403, /me, fresh roles.
#include <gtest/gtest.h>

#include "ApiTestBase.hpp"
#include "security/TokenService.hpp"

namespace matchday::testing {
namespace {

using security::Role;

class AuthorizationApiTest : public ApiTest {
protected:
    static ApiResponse createClub(const Bearer& auth) {
        return api().post("/api/v1/clubs", R"({"name": "FC Test"})", auth);
    }
};

// ---------------------------------------------------------------- 401: who are you?

TEST_F(AuthorizationApiTest, NoTokenIs401WithBearerChallenge) {
    const auto response = createClub({});

    expectProblem(response, 401);
    EXPECT_EQ(response.wwwAuthenticate, R"(Bearer realm="matchday")");
    EXPECT_EQ(count("SELECT count(*) FROM club"), 0);  // the controller never ran
}

TEST_F(AuthorizationApiTest, MalformedAuthorizationHeadersAre401) {
    for (const auto* token : {"", "garbage", "a.b.c", "Bearer abc"}) {
        SCOPED_TRACE(token);
        expectProblem(createClub(Bearer{token}), 401);
    }
}

TEST_F(AuthorizationApiTest, TokenFromAnotherServerIs401InvalidToken) {
    const security::TokenService otherServer("another-secret-that-is-long-enough-xyz");
    const auto userId = createUser("anna@example.org", "a-long-anna-password", {Role::Admin});

    const auto response = createClub(Bearer{otherServer.issue(userId, {Role::Admin}).token});

    expectProblem(response, 401);
    EXPECT_EQ(response.wwwAuthenticate, R"(Bearer realm="matchday", error="invalid_token")");
}

TEST_F(AuthorizationApiTest, TokenOfDeletedUserIs401) {
    const auto token = tokenFor("gone@example.org", {Role::Admin});
    db()->execSqlSync("DELETE FROM app_user WHERE email = 'gone@example.org'");

    expectProblem(createClub(token), 401);
}

// ---------------------------------------------------------------- 403: not allowed

TEST_F(AuthorizationApiTest, WrongRoleIs403) {
    const auto coach = tokenFor("coach@example.org", {Role::Coach});

    expectProblem(createClub(coach), 403);
    EXPECT_EQ(count("SELECT count(*) FROM club"), 0);
}

TEST_F(AuthorizationApiTest, UserWithoutRolesIs403) {
    expectProblem(createClub(tokenFor("plain@example.org", {})), 403);
}

TEST_F(AuthorizationApiTest, AdminIsAllowed) {
    EXPECT_EQ(createClub(asAdmin()).status, 201);
}

// The token still says ADMIN, but the database no longer does -> the database wins
TEST_F(AuthorizationApiTest, RemovedRoleStopsWorkingImmediately) {
    const auto token = tokenFor("former-admin@example.org", {Role::Admin});
    ASSERT_EQ(createClub(token).status, 201);

    db()->execSqlSync(
        "DELETE FROM user_role WHERE role = 'ADMIN' AND user_id = "
        "(SELECT id FROM app_user WHERE email = 'former-admin@example.org')");

    expectProblem(api().post("/api/v1/clubs", R"({"name": "FC Second"})", token), 403);
}

// The other way round: a role granted in the database counts without a new token
TEST_F(AuthorizationApiTest, GrantedRoleWorksWithoutNewLogin) {
    const auto token = tokenFor("promoted@example.org", {Role::Coach});
    expectProblem(createClub(token), 403);

    db()->execSqlSync(
        "INSERT INTO user_role (user_id, role) "
        "SELECT id, 'ADMIN' FROM app_user WHERE email = 'promoted@example.org'");

    EXPECT_EQ(createClub(token).status, 201);
}

// ---------------------------------------------------------------- public reads

TEST_F(AuthorizationApiTest, ReadEndpointsStayPublic) {
    const auto season = playedSeason(2);
    for (const auto& path :
         {std::string("/api/v1/clubs"), seasonPath(season.seasonId, "/standings"),
          seasonPath(season.seasonId, "/matches"), seasonPath(season.seasonId, "/top-scorers"),
          std::string("/api/v1/health")}) {
        SCOPED_TRACE(path);
        EXPECT_EQ(api().get(path).status, 200);
        // A broken token on a public endpoint is simply ignored
        EXPECT_EQ(api().get(path, Bearer{"garbage"}).status, 200);
    }
}

// ---------------------------------------------------------------- /me

TEST_F(AuthorizationApiTest, MeReturnsTheCurrentUser) {
    const auto token = tokenFor("referee@example.org", {Role::Referee, Role::Player});

    const auto response = api().get("/api/v1/me", token);

    ASSERT_EQ(response.status, 200) << response.body;
    EXPECT_EQ(response.json["email"].asString(), "referee@example.org");
    EXPECT_EQ(response.json["displayName"].asString(), "Test User");
    ASSERT_EQ(response.json["roles"].size(), 2U);
    EXPECT_EQ(response.json["roles"][0].asString(), "PLAYER");  // sorted
    EXPECT_EQ(response.json["roles"][1].asString(), "REFEREE");
    EXPECT_FALSE(response.json.isMember("passwordHash"));
    EXPECT_EQ(response.cacheControl, "no-store");
}

TEST_F(AuthorizationApiTest, MeWithoutTokenIs401) {
    expectProblem(api().get("/api/v1/me"), 401);
}

}  // namespace
}  // namespace matchday::testing
