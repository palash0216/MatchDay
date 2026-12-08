#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

#include "db/Migrator.hpp"

namespace fs = std::filesystem;
using matchday::db::discoverMigrations;
using matchday::db::parseMigrationFileName;

// ---------------------------------------------------------------- parseMigrationFileName

TEST(ParseMigrationFileName, ParsesVersionAndDescription) {
    // Arrange + Act
    const auto migration = parseMigrationFileName("V001__initial_schema.sql");

    // Assert
    ASSERT_TRUE(migration.has_value());
    EXPECT_EQ(migration->version, 1);
    EXPECT_EQ(migration->description, "initial schema");
}

TEST(ParseMigrationFileName, UsesOnlyTheFileNameOfAPath) {
    const auto migration = parseMigrationFileName("db/migrations/V12__add_audit_log.sql");

    ASSERT_TRUE(migration.has_value());
    EXPECT_EQ(migration->version, 12);
    EXPECT_EQ(migration->description, "add audit log");
    EXPECT_EQ(migration->path, fs::path("db/migrations/V12__add_audit_log.sql"));
}

TEST(ParseMigrationFileName, RejectsFilesThatDoNotFollowThePattern) {
    EXPECT_FALSE(parseMigrationFileName("V001_single_underscore.sql"));
    EXPECT_FALSE(parseMigrationFileName("001__missing_v.sql"));
    EXPECT_FALSE(parseMigrationFileName("V001__wrong_extension.txt"));
    EXPECT_FALSE(parseMigrationFileName("V001__has-a-hyphen.sql"));
    EXPECT_FALSE(parseMigrationFileName("README.md"));
}

// ---------------------------------------------------------------- discoverMigrations

// A fresh, empty temporary folder per test, deleted again afterwards (RAII in tests)
class DiscoverMigrationsTest : public ::testing::Test {
protected:
    void SetUp() override {
        const auto* test = ::testing::UnitTest::GetInstance()->current_test_info();
        dir_ = fs::temp_directory_path() / ("matchday_test_" + std::string(test->name()));
        fs::remove_all(dir_);
        fs::create_directories(dir_);
    }

    void TearDown() override {
        fs::remove_all(dir_);
    }

    void createFile(const std::string& name) const {
        std::ofstream(dir_ / name) << "SELECT 1;";
    }

    fs::path dir_;
};

TEST_F(DiscoverMigrationsTest, ReturnsMigrationsSortedByVersionAndIgnoresOtherFiles) {
    createFile("V010__ten.sql");
    createFile("V002__two.sql");
    createFile("notes.txt");
    createFile("V001__one.sql");

    const auto migrations = discoverMigrations(dir_);

    ASSERT_EQ(migrations.size(), 3U);
    EXPECT_EQ(migrations[0].version, 1);
    EXPECT_EQ(migrations[1].version, 2);
    EXPECT_EQ(migrations[2].version, 10);
}

TEST_F(DiscoverMigrationsTest, ThrowsOnDuplicateVersions) {
    createFile("V001__first.sql");
    createFile("V1__same_version.sql");

    EXPECT_THROW(discoverMigrations(dir_), std::runtime_error);
}

TEST_F(DiscoverMigrationsTest, ThrowsIfDirectoryDoesNotExist) {
    EXPECT_THROW(discoverMigrations(dir_ / "missing"), std::runtime_error);
}
