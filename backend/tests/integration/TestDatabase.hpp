#pragma once

#include <drogon/orm/DbClient.h>

#include <string>
#include <string_view>

namespace matchday::testing {

// Safety net: integration tests DELETE all data before every test, so they must
// never run against a real database. Only names ending in "_test" are accepted.
[[nodiscard]] bool isTestDatabaseName(std::string_view name);

// The shared connection to the test database, set up once per test run:
//   1. reads MATCHDAY_TEST_DATABASE_URL
//   2. refuses anything that is not a *_test database
//   3. applies all migrations from db/migrations
// If any step fails, available() is false and reason() says why — tests then skip
// instead of failing, so `ctest` without Docker still works.
class TestDatabase {
public:
    static TestDatabase& instance();

    [[nodiscard]] bool available() const {
        return db_ != nullptr;
    }
    [[nodiscard]] const std::string& reason() const {
        return reason_;
    }
    [[nodiscard]] const std::string& url() const {
        return url_;
    }
    [[nodiscard]] const drogon::orm::DbClientPtr& client() const {
        return db_;
    }

    // Empties every application table (not schema_migrations) and resets id counters.
    void truncateAll() const;

private:
    TestDatabase();

    std::string url_;
    std::string reason_;
    drogon::orm::DbClientPtr db_;
};

}  // namespace matchday::testing
