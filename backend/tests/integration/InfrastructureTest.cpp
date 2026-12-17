// Smoke tests for the integration test infrastructure itself (issue #51).
// If these fail, every other integration test is meaningless.
#include <gtest/gtest.h>

#include "DatabaseTest.hpp"
#include "repository/SeasonRepository.hpp"

namespace matchday::testing {
namespace {

// No database needed: the safety check is pure logic
TEST(TestDatabaseName, OnlyNamesEndingInUnderscoreTestAreAccepted) {
    EXPECT_TRUE(isTestDatabaseName("matchday_test"));
    EXPECT_FALSE(isTestDatabaseName("matchday"));
    EXPECT_FALSE(isTestDatabaseName("matchday_testing"));
    EXPECT_FALSE(isTestDatabaseName("_test"));
    EXPECT_FALSE(isTestDatabaseName(""));
}

using Infrastructure = DatabaseTest;

TEST_F(Infrastructure, AllMigrationsAreApplied) {
    EXPECT_EQ(count("SELECT count(*) FROM schema_migrations WHERE version IN (1, 2)"), 2);
    // V002 column exists
    EXPECT_EQ(count("SELECT count(*) FROM information_schema.columns "
                    "WHERE table_name = 'simulation_result' AND column_name = 'average_position'"),
              1);
}

// Time-zone-dependent bugs must not hide behind the server's configuration
TEST_F(Infrastructure, SessionsRunInUtcWhateverTheServerSetting) {
    EXPECT_EQ(db()->execSqlSync("SHOW timezone")[0][0].as<std::string>(), "UTC");
}

// The next two tests insert the SAME unique club name. Both can only pass if every
// test starts with empty tables — in whatever order they run.
TEST_F(Infrastructure, IsolationA_StartsEmpty) {
    EXPECT_EQ(count("SELECT count(*) FROM club"), 0);
    data().club("Isolation FC");
    EXPECT_EQ(count("SELECT count(*) FROM club"), 1);
}

TEST_F(Infrastructure, IsolationB_StartsEmpty) {
    EXPECT_EQ(count("SELECT count(*) FROM club"), 0);
    data().club("Isolation FC");
    EXPECT_EQ(count("SELECT count(*) FROM club"), 1);
}

TEST_F(Infrastructure, SeasonBuilderCreatesRegisteredTeams) {
    const auto season = data().season({.teams = 4, .relegationSpots = 1});

    ASSERT_EQ(season.teamIds.size(), 4U);
    EXPECT_EQ(count("SELECT count(*) FROM season_team WHERE season_id = " +
                    std::to_string(season.seasonId)),
              4);
    EXPECT_EQ(
        count("SELECT relegation_spots FROM season WHERE id = " + std::to_string(season.seasonId)),
        1);
}

TEST_F(Infrastructure, MatchBuilderSetsStatusFromScore) {
    const auto season = data().season({.teams = 2});
    data().match(season.seasonId, 1, season.teamIds[0], season.teamIds[1],
                 "2026-08-08T15:00:00+02:00", Score{.home = 2, .away = 1});
    data().match(season.seasonId, 2, season.teamIds[1], season.teamIds[0],
                 "2026-08-15T15:00:00+02:00");

    EXPECT_EQ(count("SELECT count(*) FROM match WHERE status = 'FINISHED'"), 1);
    EXPECT_EQ(count("SELECT count(*) FROM match WHERE status = 'SCHEDULED'"), 1);
}

// Proves the coroutine path works in a test binary: a real repository call
// through drogon::sync_wait, without starting the HTTP server.
TEST_F(Infrastructure, RepositoryCoroutinesRunInTests) {
    const auto season = data().season({.teams = 3});
    const repository::SeasonRepository seasons(db());

    EXPECT_TRUE(run(seasons.exists(season.seasonId)));
    EXPECT_FALSE(run(seasons.exists(season.seasonId + 1000)));
    EXPECT_EQ(run(seasons.findTeams(season.seasonId)).size(), 3U);
}

}  // namespace
}  // namespace matchday::testing
