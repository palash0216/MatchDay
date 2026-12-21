// Migration runner against a real PostgreSQL (issue #52).
//
// Isolation: every test gets its OWN empty schema and its OWN migration folder.
// The runner connects with search_path = that schema, so V001's unqualified
// "CREATE TABLE club ..." lands there — the shared test schema is never touched.
#include <gtest/gtest.h>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <future>
#include <stdexcept>
#include <string>
#include <vector>

#include "TestDatabase.hpp"
#include "db/Migrator.hpp"

namespace matchday::testing {
namespace {

namespace fs = std::filesystem;

class MigratorIntegration : public ::testing::Test {
protected:
    void SetUp() override {
        auto& database = TestDatabase::instance();
        if (!database.available()) {
            GTEST_SKIP() << database.reason();
        }
        db_ = database.client();

        // Schema and folder named after the test: easy to find when debugging
        std::string name = ::testing::UnitTest::GetInstance()->current_test_info()->name();
        std::ranges::transform(name, name.begin(), [](unsigned char c) {
            return std::isalnum(c) != 0 ? static_cast<char>(std::tolower(c)) : '_';
        });
        schema_ = "mig_" + name;

        db_->execSqlSync("DROP SCHEMA IF EXISTS " + schema_ + " CASCADE");
        db_->execSqlSync("CREATE SCHEMA " + schema_);

        dir_ = fs::temp_directory_path() / ("matchday_" + schema_);
        fs::remove_all(dir_);
        fs::create_directories(dir_);

        // libpq URI parameter: every session of the runner uses only our schema
        const auto& url = database.url();
        connInfo_ = url + (url.find('?') == std::string::npos ? "?" : "&") +
                    "options=-csearch_path%3D" + schema_;
    }

    void TearDown() override {
        if (db_) {
            db_->execSqlSync("DROP SCHEMA IF EXISTS " + schema_ + " CASCADE");
            fs::remove_all(dir_);
        }
    }

    void writeMigration(const std::string& fileName, const std::string& sql) const {
        std::ofstream(dir_ / fileName) << sql;
    }

    void copyRealMigrations() const {
        for (const auto& entry : fs::directory_iterator(MATCHDAY_MIGRATIONS_DIR)) {
            fs::copy_file(entry.path(), dir_ / entry.path().filename());
        }
    }

    [[nodiscard]] db::MigrationReport migrate() const {
        return db::runMigrations(connInfo_, dir_);
    }

    [[nodiscard]] std::vector<int> appliedVersions() const {
        std::vector<int> versions;
        for (const auto& row : db_->execSqlSync("SELECT version FROM " + schema_ +
                                                ".schema_migrations ORDER BY version")) {
            versions.push_back(row["version"].as<int>());
        }
        return versions;
    }

    [[nodiscard]] bool tableExists(const std::string& table) const {
        return !db_->execSqlSync(
                       "SELECT 1 FROM information_schema.tables "
                       "WHERE table_schema = $1 AND table_name = $2",
                       schema_, table)
                    .empty();
    }

    [[nodiscard]] const std::string& connInfo() const {
        return connInfo_;
    }
    [[nodiscard]] const fs::path& dir() const {
        return dir_;
    }

private:
    drogon::orm::DbClientPtr db_;
    std::string schema_;
    std::string connInfo_;
    fs::path dir_;
};

TEST_F(MigratorIntegration, AppliesAllRealMigrationsToAnEmptySchema) {
    copyRealMigrations();

    const auto report = migrate();

    EXPECT_EQ(report.applied, 3);
    EXPECT_EQ(report.skipped, 0);
    EXPECT_EQ(appliedVersions(), (std::vector<int>{1, 2, 3}));
    EXPECT_TRUE(tableExists("match"));
    EXPECT_TRUE(tableExists("simulation_result"));
    EXPECT_TRUE(tableExists("import_run"));
}

TEST_F(MigratorIntegration, SecondRunAppliesNothing) {
    copyRealMigrations();
    (void)migrate();

    const auto report = migrate();

    EXPECT_EQ(report.applied, 0);
    EXPECT_EQ(report.skipped, 3);
    EXPECT_EQ(appliedVersions(), (std::vector<int>{1, 2, 3}));
}

TEST_F(MigratorIntegration, OnlyNewMigrationIsAppliedOnTop) {
    writeMigration("V001__create_a.sql", "CREATE TABLE a (id INTEGER);");
    (void)migrate();
    writeMigration("V002__create_b.sql", "CREATE TABLE b (id INTEGER);");

    const auto report = migrate();

    EXPECT_EQ(report.applied, 1);
    EXPECT_EQ(report.skipped, 1);
    EXPECT_TRUE(tableExists("b"));
}

// Versions are numbers, not text: "V10" sorts before "V2" alphabetically
TEST_F(MigratorIntegration, AppliesInNumericOrderNotAlphabetical) {
    writeMigration("V2__create_a.sql", "CREATE TABLE a (id INTEGER);");
    writeMigration("V10__extend_a.sql", "ALTER TABLE a ADD COLUMN name TEXT;");  // needs a

    EXPECT_NO_THROW((void)migrate());
    EXPECT_EQ(appliedVersions(), (std::vector<int>{2, 10}));
}

TEST_F(MigratorIntegration, EditedAppliedMigrationIsRejectedAndNothingElseRuns) {
    writeMigration("V001__create_a.sql", "CREATE TABLE a (id INTEGER);");
    (void)migrate();

    // Someone "fixes" V001 instead of adding a new migration — and adds V002 too
    writeMigration("V001__create_a.sql", "CREATE TABLE a (id BIGINT);");
    writeMigration("V002__create_b.sql", "CREATE TABLE b (id INTEGER);");

    try {
        (void)migrate();
        FAIL() << "expected a checksum error";
    } catch (const std::runtime_error& error) {
        EXPECT_NE(std::string(error.what()).find("V1 was modified"), std::string::npos)
            << error.what();
    }
    EXPECT_FALSE(tableExists("b"));
    EXPECT_EQ(appliedVersions(), (std::vector<int>{1}));
}

TEST_F(MigratorIntegration, FailingMigrationIsRolledBackCompletely) {
    writeMigration("V001__create_a.sql", "CREATE TABLE a (id INTEGER);");
    // First statement is fine, second is broken: the whole file must be undone
    writeMigration("V002__broken.sql",
                   "CREATE TABLE b (id INTEGER);\n"
                   "INSERT INTO table_that_does_not_exist VALUES (1);");

    EXPECT_THROW((void)migrate(), std::runtime_error);

    EXPECT_TRUE(tableExists("a"));   // V001 stays applied
    EXPECT_FALSE(tableExists("b"));  // nothing of V002 is left
    EXPECT_EQ(appliedVersions(), (std::vector<int>{1}));

    // After fixing the file, the next run continues where it stopped
    writeMigration("V002__broken.sql", "CREATE TABLE b (id INTEGER);");
    const auto report = migrate();
    EXPECT_EQ(report.applied, 1);
    EXPECT_TRUE(tableExists("b"));
}

// What BEGIN ... COMMIT in the runner really protects: the migration and its
// bookkeeping row are ONE unit. (A multi-statement file alone is already atomic in
// PostgreSQL, so the test above would pass even without our transaction.)
// Here the file succeeds but recording it fails (duplicate key) -> the file's
// changes must be rolled back too, or the next run would apply V001 a second time.
TEST_F(MigratorIntegration, MigrationAndItsRecordAreCommittedTogether) {
    writeMigration("V001__records_itself.sql",
                   "CREATE TABLE a (id INTEGER);\n"
                   "INSERT INTO schema_migrations (version, description, checksum) "
                   "VALUES (1, 'sneaky', 'x');");

    EXPECT_THROW((void)migrate(), std::runtime_error);

    EXPECT_FALSE(tableExists("a"));
    EXPECT_TRUE(appliedVersions().empty());
}

// Two runners at the same moment (e.g. two server instances starting).
// Without pg_advisory_lock both would run V001 -> "relation a already exists".
TEST_F(MigratorIntegration, ConcurrentRunnersApplyEachMigrationExactlyOnce) {
    writeMigration("V001__slow.sql", "SELECT pg_sleep(0.5); CREATE TABLE a (id INTEGER);");
    writeMigration("V002__create_b.sql", "CREATE TABLE b (id INTEGER);");

    const auto run = [this] { return db::runMigrations(connInfo(), dir()); };
    auto first = std::async(std::launch::async, run);
    auto second = std::async(std::launch::async, run);
    const auto reportA = first.get();  // .get() rethrows if that runner failed
    const auto reportB = second.get();

    EXPECT_EQ(reportA.applied + reportB.applied, 2);  // each migration once in total
    EXPECT_EQ(reportA.skipped + reportB.skipped, 2);  // the waiting runner skips both
    EXPECT_EQ(appliedVersions(), (std::vector<int>{1, 2}));
}

TEST_F(MigratorIntegration, UnreachableDatabaseGivesAClearError) {
    writeMigration("V001__create_a.sql", "CREATE TABLE a (id INTEGER);");

    try {
        (void)db::runMigrations("postgresql://nobody@127.0.0.1:1/none?connect_timeout=2", dir());
        FAIL() << "expected a connection error";
    } catch (const std::runtime_error& error) {
        EXPECT_NE(std::string(error.what()).find("Connection failed"), std::string::npos)
            << error.what();
    }
}

}  // namespace
}  // namespace matchday::testing
