// Migration V003 (issue #74): external ids and import runs — the database rules.
// Each test tries to break one rule and expects PostgreSQL to refuse.
#include <drogon/orm/Exception.h>
#include <gtest/gtest.h>

#include <string>

#include "DatabaseTest.hpp"

namespace matchday::testing {
namespace {

class ExternalDataSchemaTest : public DatabaseTest {
protected:
    // true if PostgreSQL accepted the statement
    bool accepts(const std::string& sql) {
        try {
            db()->execSqlSync(sql);
            return true;
        } catch (const drogon::orm::DrogonDbException&) {
            return false;
        }
    }
};

// ---------------------------------------------------------------- external ids

TEST_F(ExternalDataSchemaTest, HandMadeRowsNeedNoExternalId) {
    EXPECT_TRUE(accepts("INSERT INTO league (name) VALUES ('Kreisliga A')"));
    EXPECT_TRUE(accepts("INSERT INTO league (name) VALUES ('Kreisliga B')"));  // many NULLs ok
}

TEST_F(ExternalDataSchemaTest, ExternalIdIsUniquePerSource) {
    ASSERT_TRUE(
        accepts("INSERT INTO league (name, external_source, external_id) "
                "VALUES ('1. Bundesliga', 'openligadb', 'bl1')"));

    // Same source + id again: refused (this is what makes imports idempotent)
    EXPECT_FALSE(
        accepts("INSERT INTO league (name, external_source, external_id) "
                "VALUES ('Bundesliga copy', 'openligadb', 'bl1')"));
}

TEST_F(ExternalDataSchemaTest, SameExternalIdInDifferentTablesIsFine) {
    const auto club = data().club("FC Bayern München");
    EXPECT_TRUE(
        accepts("INSERT INTO league (name, external_source, external_id) "
                "VALUES ('L', 'openligadb', '40')"));
    EXPECT_TRUE(accepts("INSERT INTO team (club_id, name, external_source, external_id) VALUES (" +
                        std::to_string(club) + ", 'Bayern', 'openligadb', '40')"));
}

TEST_F(ExternalDataSchemaTest, SourceAndIdComeAsAPair) {
    EXPECT_FALSE(accepts("INSERT INTO league (name, external_source) VALUES ('X', 'openligadb')"));
    EXPECT_FALSE(accepts("INSERT INTO league (name, external_id) VALUES ('Y', 'bl1')"));
}

TEST_F(ExternalDataSchemaTest, OnlyKnownSourcesAreAccepted) {
    EXPECT_FALSE(
        accepts("INSERT INTO league (name, external_source, external_id) "
                "VALUES ('Z', 'some-random-site', '1')"));
}

TEST_F(ExternalDataSchemaTest, EveryImportedTableHasTheColumns) {
    for (const auto* table : {"league", "season", "team", "player", "match", "match_event"}) {
        SCOPED_TRACE(table);
        EXPECT_EQ(count(std::string("SELECT count(*) FROM information_schema.columns WHERE "
                                    "table_name = '") +
                        table + "' AND column_name IN ('external_source', 'external_id')"),
                  2);
        EXPECT_EQ(count(std::string("SELECT count(*) FROM pg_indexes WHERE tablename = '") + table +
                        "' AND indexdef LIKE '%external_source, external_id%'"),
                  1);
    }
}

// ---------------------------------------------------------------- import runs

TEST_F(ExternalDataSchemaTest, OnlyOneRunningImportPerLeagueAndSeason) {
    const std::string start =
        "INSERT INTO import_run (source, league_shortcut, season_year) "
        "VALUES ('openligadb', 'bl1', 2024)";
    ASSERT_TRUE(accepts(start));

    EXPECT_FALSE(accepts(start));  // a second one while the first runs
    EXPECT_TRUE(
        accepts("INSERT INTO import_run (source, league_shortcut, season_year) "
                "VALUES ('openligadb', 'bl2', 2024)"));  // other league: fine

    // Once the first one is finished, a new run may start
    ASSERT_TRUE(
        accepts("UPDATE import_run SET status = 'SUCCEEDED', finished_at = now() "
                "WHERE league_shortcut = 'bl1'"));
    EXPECT_TRUE(accepts(start));
}

TEST_F(ExternalDataSchemaTest, FinishedAtMatchesStatus) {
    EXPECT_FALSE(
        accepts("INSERT INTO import_run (source, league_shortcut, season_year, status) "
                "VALUES ('openligadb', 'bl1', 2024, 'SUCCEEDED')"));  // no finished_at
    EXPECT_FALSE(
        accepts("INSERT INTO import_run (source, league_shortcut, season_year, "
                "finished_at) VALUES ('openligadb', 'bl1', 2024, now())"));  // RUNNING
}

TEST_F(ExternalDataSchemaTest, ImportParametersAreValidatedByTheDatabaseToo) {
    EXPECT_FALSE(
        accepts("INSERT INTO import_run (source, league_shortcut, season_year) "
                "VALUES ('openligadb', '../etc/passwd', 2024)"));
    EXPECT_FALSE(
        accepts("INSERT INTO import_run (source, league_shortcut, season_year) "
                "VALUES ('openligadb', 'BL1', 2024)"));  // lower case only
    EXPECT_FALSE(
        accepts("INSERT INTO import_run (source, league_shortcut, season_year) "
                "VALUES ('openligadb', 'bl1', 1850)"));
}

TEST_F(ExternalDataSchemaTest, IssuesBelongToARunAndDisappearWithIt) {
    ASSERT_TRUE(
        accepts("INSERT INTO import_run (source, league_shortcut, season_year) "
                "VALUES ('openligadb', 'bl1', 2024)"));
    ASSERT_TRUE(
        accepts("INSERT INTO import_issue (run_id, external_id, reason) "
                "SELECT id, '63928', 'home team equals away team' FROM import_run"));
    EXPECT_FALSE(
        accepts("INSERT INTO import_issue (run_id, reason) "
                "SELECT id, '' FROM import_run"));  // empty reason

    ASSERT_TRUE(accepts("DELETE FROM import_run"));
    EXPECT_EQ(count("SELECT count(*) FROM import_issue"), 0);
}

}  // namespace
}  // namespace matchday::testing
