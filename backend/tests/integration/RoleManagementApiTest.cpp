// PUT / DELETE /api/v1/users/{userId}/roles/{role} (issue #65)
#include <gtest/gtest.h>

#include <string>

#include "ApiTestBase.hpp"

namespace matchday::testing {
namespace {

using security::Role;

class RoleManagementApiTest : public ApiTest {
protected:
    static std::string rolePath(std::int64_t userId, const std::string& role) {
        return "/api/v1/users/" + std::to_string(userId) + "/roles/" + role;
    }
    static ApiResponse grant(std::int64_t userId, const std::string& role, const Bearer& auth) {
        return api().send(drogon::Put, rolePath(userId, role), auth);
    }
    static ApiResponse revoke(std::int64_t userId, const std::string& role, const Bearer& auth) {
        return api().send(drogon::Delete, rolePath(userId, role), auth);
    }
    // Fails the test (instead of reading a row that does not exist) if the user is
    // missing. Drogon 1.8 silently returned garbage for result[0] on an empty result;
    // 1.9 asserts — that is how this helper's bug was found.
    std::int64_t idOf(const std::string& email) {
        const auto rows = db()->execSqlSync("SELECT id FROM app_user WHERE email = $1", email);
        if (rows.empty()) {
            ADD_FAILURE() << "no user " << email << " — create it first";
            return -1;
        }
        return rows[0]["id"].as<std::int64_t>();
    }
    long long roleRows(std::int64_t userId) {
        return count("SELECT count(*) FROM user_role WHERE user_id = " + std::to_string(userId));
    }
};

// ---------------------------------------------------------------- granting

TEST_F(RoleManagementApiTest, AdminGrantsARoleThatWorksImmediately) {
    const auto coachToken = tokenFor("coach@example.org", {Role::Coach});
    const auto coachId = idOf("coach@example.org");
    expectProblem(api().post("/api/v1/clubs", R"({"name": "FC Before"})", coachToken), 403);

    const auto response = grant(coachId, "ADMIN", asAdmin());

    EXPECT_EQ(response.status, 204) << response.body;
    EXPECT_TRUE(response.body.empty());
    // Same token as before, new role in the database -> allowed now
    EXPECT_EQ(api().post("/api/v1/clubs", R"({"name": "FC After"})", coachToken).status, 201);
    EXPECT_EQ(api().get("/api/v1/me", coachToken).json["roles"].size(), 2U);
}

TEST_F(RoleManagementApiTest, GrantingTwiceIsIdempotent) {
    const auto userId = createUser("ref@example.org", "a-long-referee-password");

    EXPECT_EQ(grant(userId, "REFEREE", asAdmin()).status, 204);
    EXPECT_EQ(grant(userId, "REFEREE", asAdmin()).status, 204);
    EXPECT_EQ(roleRows(userId), 1);
}

// ---------------------------------------------------------------- revoking

TEST_F(RoleManagementApiTest, AdminRevokesARoleThatStopsWorkingImmediately) {
    const auto otherAdmin = tokenFor("second-admin@example.org", {Role::Admin});
    const auto otherId = idOf("second-admin@example.org");
    ASSERT_EQ(api().post("/api/v1/clubs", R"({"name": "FC One"})", otherAdmin).status, 201);

    EXPECT_EQ(revoke(otherId, "ADMIN", asAdmin()).status, 204);

    expectProblem(api().post("/api/v1/clubs", R"({"name": "FC Two"})", otherAdmin), 403);
}

TEST_F(RoleManagementApiTest, RevokingAMissingRoleIsIdempotent) {
    const auto userId = createUser("plain@example.org", "a-long-plain-password");

    EXPECT_EQ(revoke(userId, "COACH", asAdmin()).status, 204);
    EXPECT_EQ(roleRows(userId), 0);
}

// ---------------------------------------------------------------- lock-out protection

TEST_F(RoleManagementApiTest, AdminCannotRemoveTheirOwnAdminRole) {
    const auto& admin = asAdmin();
    const auto adminId = idOf("admin@test.example");

    const auto response = revoke(adminId, "ADMIN", admin);

    expectProblem(response, 409);
    // Still an admin
    EXPECT_EQ(api().post("/api/v1/clubs", R"({"name": "FC Still"})", admin).status, 201);
}

TEST_F(RoleManagementApiTest, AdminMayRemoveTheirOwnOtherRoles) {
    const auto& admin = asAdmin();
    const auto adminId = idOf("admin@test.example");
    ASSERT_EQ(grant(adminId, "COACH", admin).status, 204);

    EXPECT_EQ(revoke(adminId, "COACH", admin).status, 204);
    EXPECT_EQ(roleRows(adminId), 1);  // only ADMIN left
}

// ---------------------------------------------------------------- who may do this

TEST_F(RoleManagementApiTest, OnlyAdminsCanManageRoles) {
    (void)asAdmin();  // the admin must exist: the coach tries to demote them below
    const auto coach = tokenFor("coach@example.org", {Role::Coach});
    const auto coachId = idOf("coach@example.org");

    expectProblem(grant(coachId, "COACH", {}), 401);
    // Privilege escalation attempt: a coach promoting themselves
    expectProblem(grant(coachId, "ADMIN", coach), 403);
    expectProblem(revoke(idOf("admin@test.example"), "ADMIN", coach), 403);
    EXPECT_EQ(roleRows(coachId), 1);
}

// ---------------------------------------------------------------- input

TEST_F(RoleManagementApiTest, UnknownUserIs404) {
    expectProblem(grant(999999, "COACH", asAdmin()), 404);
    expectProblem(revoke(999999, "COACH", asAdmin()), 404);
}

TEST_F(RoleManagementApiTest, InvalidRoleOrIdIs400) {
    const auto userId = createUser("x@example.org", "a-long-enough-password");

    expectProblem(grant(userId, "KING", asAdmin()), 400);
    expectProblem(grant(userId, "admin", asAdmin()), 400);  // exact, upper case
    expectProblem(api().send(drogon::Put, "/api/v1/users/abc/roles/COACH", asAdmin()), 400);
    expectProblem(api().send(drogon::Put, "/api/v1/users/0/roles/COACH", asAdmin()), 400);
}

}  // namespace
}  // namespace matchday::testing
