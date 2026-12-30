#include <gtest/gtest.h>

#include <string>

#include "DatabaseTest.hpp"
#include "app/SchemaCheck.hpp"
#include "db/Migrator.hpp"

namespace matchday::testing {
namespace {

// CMake computes the number from the file names; if that logic broke (or a build
// directory were stale) the server would demand the wrong schema
TEST(SchemaVersionTest, RequiredVersionIsTheNewestMigrationFile) {
    const auto migrations = db::discoverMigrations(MATCHDAY_MIGRATIONS_DIR);
    ASSERT_FALSE(migrations.empty());
    EXPECT_EQ(app::kRequiredSchemaVersion, migrations.back().version);
}

TEST(SchemaVersionTest, ProblemSaysWhatToDo) {
    EXPECT_EQ((app::SchemaStatus{.databaseUp = true, .current = 3, .required = 3}).problem(), "");
    EXPECT_TRUE((app::SchemaStatus{.databaseUp = true, .current = 4, .required = 3}).ready())
        << "a newer database is fine: migrations only add";
    EXPECT_EQ((app::SchemaStatus{.databaseUp = true, .current = 2, .required = 3}).problem(),
              "database schema is at V2, this server needs V3: run matchday-migrate");
    EXPECT_EQ((app::SchemaStatus{.databaseUp = false}).problem(), "database unreachable");
}

using SchemaCheckTest = DatabaseTest;

TEST_F(SchemaCheckTest, TheTestDatabaseIsUpToDate) {
    const auto status = run(app::checkSchema(db()));
    EXPECT_TRUE(status.databaseUp);
    EXPECT_EQ(status.current, app::kRequiredSchemaVersion);
    EXPECT_TRUE(status.ready());
}

// A brand-new database has no schema_migrations table at all: reachable, version 0
TEST_F(SchemaCheckTest, ANeverMigratedDatabaseIsReachableButAtVersionZero) {
    const std::string name = "matchday_fresh_test";
    db()->execSqlSync("DROP DATABASE IF EXISTS " + name);
    db()->execSqlSync("CREATE DATABASE " + name);
    std::string url = TestDatabase::instance().url();
    url.replace(url.rfind('/') + 1, std::string::npos, name);
    {
        const auto fresh = drogon::orm::DbClient::newPgClient(url, 1);
        const auto status = run(app::checkSchema(fresh));
        EXPECT_TRUE(status.databaseUp);
        EXPECT_EQ(status.current, 0);
        EXPECT_FALSE(status.ready());
    }
    db()->execSqlSync("DROP DATABASE IF EXISTS " + name + " WITH (FORCE)");
}

TEST_F(SchemaCheckTest, AnUnreachableDatabaseIsDown) {
    // Port 1: nothing listens there. A short timeout keeps the test fast.
    const auto nowhere =
        drogon::orm::DbClient::newPgClient("postgresql://nobody@127.0.0.1:1/matchday_test", 1);
    nowhere->setTimeout(1.0);
    const auto status = run(app::checkSchema(nowhere));
    EXPECT_FALSE(status.databaseUp);
    EXPECT_EQ(status.problem(), "database unreachable");
}

}  // namespace
}  // namespace matchday::testing
