#pragma once

#include <drogon/utils/coroutine.h>
#include <gtest/gtest.h>

#include <optional>
#include <string>
#include <utility>

#include "TestData.hpp"
#include "TestDatabase.hpp"

namespace matchday::testing {

// Base fixture for every test that needs PostgreSQL.
//   SetUp: skip if no test database, otherwise empty all tables
//   -> every test starts from the same clean state, in any order
class DatabaseTest : public ::testing::Test {
protected:
    void SetUp() override {
        auto& database = TestDatabase::instance();
        if (!database.available()) {
            GTEST_SKIP() << database.reason();
        }
        database.truncateAll();
        db_ = database.client();
        data_.emplace(db_);
    }

    [[nodiscard]] const drogon::orm::DbClientPtr& db() const {
        return db_;
    }
    [[nodiscard]] TestData& data() {
        return *data_;
    }

    // Runs a coroutine (e.g. a repository call) to completion and returns its result.
    // Fine in tests; never do this inside the server (it blocks the thread).
    template <typename T>
    static T run(drogon::Task<T> task) {
        return drogon::sync_wait(std::move(task));
    }

    // Single-value query helper: count("SELECT count(*) FROM club")
    [[nodiscard]] long long count(const std::string& sql) const {
        return db_->execSqlSync(sql)[0][0].as<long long>();
    }

private:
    drogon::orm::DbClientPtr db_;
    std::optional<TestData> data_;
};

}  // namespace matchday::testing
