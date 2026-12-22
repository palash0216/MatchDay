// Access matrix (issue #67): EVERY endpoint × EVERY kind of caller.
//
// One table says who may call what. The test checks all combinations, and a second
// test compares the table with the routes Drogon actually has: a new endpoint
// without an entry here makes the build red, so nobody can forget to decide
// who may call it.
#include <drogon/drogon.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <ostream>
#include <regex>
#include <set>
#include <string>
#include <vector>

#include "ApiTestBase.hpp"

namespace matchday::testing {
namespace {

using security::Role;

enum class Access : unsigned char {
    Public,         // anyone, no token needed
    Authenticated,  // any logged-in user
    Admin,          // role ADMIN
};

struct Endpoint {
    drogon::HttpMethod method;
    std::string path;  // route pattern as registered, e.g. /api/v1/clubs/{id}
    Access access;
    std::string body;  // for POST: a valid JSON body
};

// THE access rules of the API. Keep in sync with docs/security.md and openapi.yaml.
const std::vector<Endpoint>& endpoints() {
    static const std::vector<Endpoint> table = {
        {drogon::Get, "/api/v1/health", Access::Public, ""},
        {drogon::Get, "/api/v1/health/ready", Access::Public, ""},
        {drogon::Post, "/api/v1/auth/login", Access::Public,
         R"({"email": "x@example.org", "password": "irrelevant"})"},
        {drogon::Get, "/api/v1/clubs", Access::Public, ""},
        {drogon::Get, "/api/v1/clubs/{id}", Access::Public, ""},
        {drogon::Get, "/api/v1/seasons", Access::Public, ""},
        {drogon::Get, "/api/v1/seasons/{id}", Access::Public, ""},
        {drogon::Get, "/api/v1/seasons/{id}/standings", Access::Public, ""},
        {drogon::Get, "/api/v1/seasons/{id}/matches", Access::Public, ""},
        {drogon::Get, "/api/v1/seasons/{id}/top-scorers", Access::Public, ""},
        {drogon::Get, "/api/v1/seasons/{id}/simulations/latest", Access::Public, ""},
        {drogon::Get, "/api/v1/me", Access::Authenticated, ""},
        {drogon::Post, "/api/v1/clubs", Access::Admin, R"({"name": "Matrix FC"})"},
        {drogon::Post, "/api/v1/seasons/{id}/fixtures", Access::Admin,
         R"({"firstKickoff": "2026-08-08T15:00:00+02:00"})"},
        {drogon::Post, "/api/v1/seasons/{id}/simulations", Access::Admin,
         R"({"iterations": 1000})"},
        {drogon::Put, "/api/v1/users/{userId}/roles/{role}", Access::Admin, ""},
        {drogon::Delete, "/api/v1/users/{userId}/roles/{role}", Access::Admin, ""},
        // Season 1900 is invalid on purpose: an allowed call answers 400 instead of
        // starting a background import that would outlive this test
        {drogon::Post, "/api/v1/imports", Access::Admin, R"({"league": "bl1", "season": 1900})"},
        {drogon::Get, "/api/v1/imports", Access::Admin, ""},
        {drogon::Get, "/api/v1/imports/{id}", Access::Admin, ""},
    };
    return table;
}

// Own mapping: older Drogon versions have no to_string for HttpMethod
std::string methodName(drogon::HttpMethod method) {
    switch (method) {
        case drogon::Get:
            return "GET";
        case drogon::Post:
            return "POST";
        case drogon::Put:
            return "PUT";
        case drogon::Delete:
            return "DELETE";
        case drogon::Patch:
            return "PATCH";
        case drogon::Head:
            return "HEAD";
        case drogon::Options:
            return "OPTIONS";
        default:
            return "OTHER";
    }
}

// "/api/v1/clubs/{id}" -> "/api/v1/clubs/{}": compare routes by shape
std::string shape(const std::string& path) {
    static const std::regex placeholder(R"(\{[^}]*\})");
    return std::regex_replace(path, placeholder, "{}");
}

// Readable test output instead of a byte dump
void PrintTo(const Endpoint& endpoint, std::ostream* out) {
    *out << methodName(endpoint.method) << ' ' << endpoint.path;
}

// Access control said no — as opposed to a business answer that happens to use the
// same status (e.g. 401 "invalid-credentials" from the login itself). The Problem
// type tells them apart.
bool deniedLogin(const ApiResponse& r) {
    return r.status == 401 && r.json["type"].asString().ends_with("/unauthorized");
}
bool deniedRole(const ApiResponse& r) {
    return r.status == 403 && r.json["type"].asString().ends_with("/forbidden");
}

struct Caller {
    std::string name;
    Bearer token;
    bool loggedIn = false;
    bool admin = false;
};

class AccessMatrixTest : public ApiTest, public ::testing::WithParamInterface<Endpoint> {
protected:
    void SetUp() override {
        ApiTest::SetUp();
        if (IsSkipped()) {
            return;
        }
        // Real ids so that allowed calls reach the controller
        const auto season = data().season({.teams = 2});
        seasonId_ = season.seasonId;
        clubId_ = data().club("Matrix Club");
        targetUserId_ = createUser("target@example.org", "a-long-target-password");

        callers_ = {
            {.name = "anonymous", .token = {}, .loggedIn = false, .admin = false},
            {.name = "invalid token",
             .token = Bearer{"garbage"},
             .loggedIn = false,
             .admin = false},
            {.name = "no roles",
             .token = tokenFor("none@example.org", {}),
             .loggedIn = true,
             .admin = false},
            {.name = "PLAYER",
             .token = tokenFor("player@example.org", {Role::Player}),
             .loggedIn = true,
             .admin = false},
            {.name = "COACH",
             .token = tokenFor("coach@example.org", {Role::Coach}),
             .loggedIn = true,
             .admin = false},
            {.name = "REFEREE",
             .token = tokenFor("referee@example.org", {Role::Referee}),
             .loggedIn = true,
             .admin = false},
            {.name = "ADMIN", .token = asAdmin(), .loggedIn = true, .admin = true},
        };
    }

    [[nodiscard]] std::string concretePath(const std::string& pattern) const {
        std::string path = pattern;
        const auto replace = [&path](const std::string& from, const std::string& to) {
            if (const auto at = path.find(from); at != std::string::npos) {
                path.replace(at, from.size(), to);
            }
        };
        replace("/clubs/{id}", "/clubs/" + std::to_string(clubId_));
        replace("/seasons/{id}", "/seasons/" + std::to_string(seasonId_));
        replace("/imports/{id}", "/imports/999999");  // reaching the 404 is enough
        replace("{userId}", std::to_string(targetUserId_));
        replace("{role}", "COACH");
        return path;
    }

    [[nodiscard]] ApiResponse call(const Endpoint& endpoint, const Bearer& token) const {
        const auto path = concretePath(endpoint.path);
        if (endpoint.method == drogon::Post) {
            return api().post(path, endpoint.body, token);
        }
        return api().send(endpoint.method, path, token);
    }

    [[nodiscard]] const std::vector<Caller>& callers() const {
        return callers_;
    }

private:
    std::int64_t seasonId_ = 0;
    std::int64_t clubId_ = 0;
    std::int64_t targetUserId_ = 0;
    std::vector<Caller> callers_;
};

// What counts: authentication/authorization ONLY. An allowed call may still
// answer 400/404/409/422 (business rules) — it just must not be 401 or 403.
TEST_P(AccessMatrixTest, OnlyTheRightCallersGetThrough) {
    const auto& endpoint = GetParam();
    for (const auto& caller : callers()) {
        SCOPED_TRACE(methodName(endpoint.method) + " " + endpoint.path + " as " + caller.name);
        const auto response = call(endpoint, caller.token);

        const bool needsLogin = endpoint.access != Access::Public;
        const bool needsAdmin = endpoint.access == Access::Admin;
        if (needsLogin && !caller.loggedIn) {
            EXPECT_TRUE(deniedLogin(response)) << response.status << ' ' << response.body;
        } else if (needsAdmin && !caller.admin) {
            EXPECT_TRUE(deniedRole(response)) << response.status << ' ' << response.body;
        } else {
            EXPECT_FALSE(deniedLogin(response) || deniedRole(response)) << response.body;
            EXPECT_LT(response.status, 500) << response.body;  // allowed calls must not crash
        }
    }
}

std::string testName(const ::testing::TestParamInfo<Endpoint>& info) {
    std::string name = methodName(info.param.method) + info.param.path;
    std::ranges::replace_if(
        name, [](char c) { return std::isalnum(static_cast<unsigned char>(c)) == 0; }, '_');
    return name;
}

INSTANTIATE_TEST_SUITE_P(AllEndpoints, AccessMatrixTest, ::testing::ValuesIn(endpoints()),
                         testName);

// The table must list exactly the routes the server has — no more, no less
class AccessMatrixCoverage : public ApiTest {};

TEST_F(AccessMatrixCoverage, EveryRegisteredRouteHasAnAccessRule) {
    std::set<std::string> inTable;
    for (const auto& endpoint : endpoints()) {
        inTable.insert(methodName(endpoint.method) + " " + shape(endpoint.path));
    }
    std::set<std::string> registered;
    for (const auto& [path, method, description] : drogon::app().getHandlersInfo()) {
        if (method == drogon::Options || method == drogon::Head) {
            continue;  // added automatically by Drogon
        }
        registered.insert(methodName(method) + " " + shape(path));
    }

    for (const auto& route : registered) {
        EXPECT_TRUE(inTable.contains(route))
            << route << " has no entry in the access matrix — decide who may call it";
    }
    for (const auto& route : inTable) {
        EXPECT_TRUE(registered.contains(route)) << route << " is in the matrix but not served";
    }
}

}  // namespace
}  // namespace matchday::testing
