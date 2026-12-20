#pragma once

#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "DatabaseTest.hpp"
#include "TestServer.hpp"
#include "security/PasswordHasher.hpp"
#include "security/Role.hpp"

namespace matchday::testing {

// Base fixture for HTTP tests: empty tables + the running test server
class ApiTest : public DatabaseTest {
protected:
    void SetUp() override {
        DatabaseTest::SetUp();
        if (IsSkipped()) {
            return;
        }
        if (!TestServer::instance().available()) {
            GTEST_SKIP() << TestServer::instance().reason();
        }
        TestServer::instance().resetLoginRateLimits();
    }

    static const TestServer& api() {
        return TestServer::instance();
    }

    // A user stored directly in the database (Fast hash, like the test server uses)
    std::int64_t createUser(const std::string& email, const std::string& password,
                            const std::vector<security::Role>& roles = {}) {
        const security::PasswordHasher hasher(security::HashCost::Fast);
        const auto id = db()->execSqlSync(
                                "INSERT INTO app_user (email, display_name, password_hash) "
                                "VALUES ($1, 'Test User', $2) RETURNING id",
                                email, hasher.hash(password))[0]["id"]
                            .as<std::int64_t>();
        for (const auto role : roles) {
            db()->execSqlSync("INSERT INTO user_role (user_id, role) VALUES ($1, $2)", id,
                              std::string(security::toString(role)));
        }
        return id;
    }

    // Logs in a user with the given roles and returns their token
    Bearer tokenFor(const std::string& email, const std::vector<security::Role>& roles) {
        const std::string password = "password-for-" + email;
        createUser(email, password, roles);
        const auto response = login(email, password);
        EXPECT_EQ(response.status, 200) << response.body;
        return Bearer{response.json["accessToken"].asString()};
    }

    // An ADMIN token, created once per test (tables are emptied between tests)
    const Bearer& asAdmin() {
        if (!admin_) {
            admin_ = tokenFor("admin@test.example", {security::Role::Admin});
        }
        return *admin_;
    }

    // POST /auth/login; returns the response (token in json["accessToken"])
    static ApiResponse login(const std::string& email, const std::string& password) {
        Json::Value body;
        body["email"] = email;
        body["password"] = password;
        return api().postJson("/api/v1/auth/login", body);
    }

    static std::string seasonPath(std::int64_t seasonId, const std::string& rest) {
        return "/api/v1/seasons/" + std::to_string(seasonId) + rest;
    }

    // Every error must be RFC 9457 Problem JSON with a matching status field
    static void expectProblem(const ApiResponse& response, int status) {
        EXPECT_EQ(response.status, status) << response.body;
        EXPECT_EQ(response.contentType, "application/problem+json") << response.body;
        EXPECT_TRUE(response.json["type"].isString()) << response.body;
        EXPECT_TRUE(response.json["title"].isString()) << response.body;
        EXPECT_EQ(response.json["status"].asInt(), status) << response.body;
    }

    // A season with fixtures and some played matches: the usual starting point
    SeasonData playedSeason(int teams = 4) {
        const auto season = data().season({.teams = teams});
        Json::Value body;
        body["firstKickoff"] = "2026-08-08T15:00:00+02:00";
        const auto created =
            api().postJson(seasonPath(season.seasonId, "/fixtures"), body, asAdmin());
        EXPECT_EQ(created.status, 201) << created.body;
        // Play matchday 1: home team always wins 2:1
        db()->execSqlSync(
            "UPDATE match SET status = 'FINISHED', home_goals = 2, away_goals = 1 "
            "WHERE season_id = $1 AND matchday = 1",
            season.seasonId);
        return season;
    }

private:
    std::optional<Bearer> admin_;
};

}  // namespace matchday::testing
