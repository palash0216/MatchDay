#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <thread>

#include "DatabaseTest.hpp"
#include "OpenLigaDbTestData.hpp"
#include "importer/Importer.hpp"
#include "importer/OpenLigaDbParser.hpp"
#include "importer/SafeHttpClient.hpp"
#include "repository/SeasonRepository.hpp"

namespace matchday::importer {
namespace {

using namespace std::chrono_literals;

// The recorded 2024/25 matchday 1: 1 league, 1 season, 18 teams, 9 matches,
// 30 goals by 24 different players -> 83 records
constexpr int kTeams = 18;
constexpr int kMatches = 9;
constexpr int kGoals = 30;
constexpr int kPlayers = 24;
constexpr int kRecords = 1 + 1 + kTeams + kMatches + kGoals + kPlayers;

ExternalSeason recorded() {
    const auto teams = testdata::teamsJson();
    const auto matches = testdata::matchesJson();
    return OpenLigaDbParser::parse({.teamsJson = teams, .matchesJson = matches}, "bl1", 2024);
}

ImportRequest requestFor(int seasonYear) {
    ImportRequest request;
    request.leagueShortcut = "bl1";
    request.seasonYear = seasonYear;
    return request;
}

ExternalMatch& matchById(ExternalSeason& season, const std::string& id) {
    for (auto& match : season.matches) {
        if (match.externalId == id) {
            return match;
        }
    }
    throw std::runtime_error("no match " + id);
}

// Stands in for OpenLigaDB: returns whatever the test put into `data`, or fails
class FakeSource final : public MatchDataSource {
public:
    ExternalSeason data = recorded();
    std::function<void()> failWith;  // set to make fetchSeason throw

    ExternalSeason fetchSeason(const std::string& /*league*/, int /*season*/) override {
        if (failWith) {
            failWith();
        }
        return data;
    }
};

class ImporterTest : public testing::DatabaseTest {
protected:
    FakeSource source;

    ImportReport import(bool dryRun = false, std::optional<std::int64_t> userId = std::nullopt) {
        Importer importer(db(), source);
        return importer.run({.leagueShortcut = "bl1",
                             .seasonYear = 2024,
                             .dryRun = dryRun,
                             .startedByUserId = userId});
    }

    // external id -> our id, to prove that a re-import keeps every row
    std::map<std::string, std::int64_t> idsOf(const std::string& table) {
        std::map<std::string, std::int64_t> ids;
        for (const auto& row : db()->execSqlSync("SELECT external_id, id FROM " + table +
                                                 " WHERE external_source IS NOT NULL")) {
            ids[row["external_id"].as<std::string>()] = row["id"].as<std::int64_t>();
        }
        return ids;
    }

    std::string runColumn(std::int64_t runId, const std::string& column) {
        const auto row = db()->execSqlSync(
            "SELECT " + column + "::text AS v FROM import_run WHERE id = $1", runId);
        return row.at(0)["v"].isNull() ? "<null>" : row.at(0)["v"].as<std::string>();
    }

    long long importedRows() {
        return count(
            "SELECT (SELECT count(*) FROM league) + (SELECT count(*) FROM season) + "
            "(SELECT count(*) FROM team) + (SELECT count(*) FROM match) + "
            "(SELECT count(*) FROM match_event) + (SELECT count(*) FROM player)");
    }
};

// ===== The happy path ==================================================================

TEST_F(ImporterTest, FirstImportCreatesTheWholeSeason) {
    const auto userId = db()->execSqlSync(
                                "INSERT INTO app_user (email, password_hash, display_name) "
                                "VALUES ('admin@x.example', 'h', 'Admin') RETURNING id")[0]["id"]
                            .as<std::int64_t>();
    const auto report = import(false, userId);

    ASSERT_EQ(report.status, RunStatus::Succeeded) << report.error;
    EXPECT_EQ(report.counts.teams.created, kTeams);
    EXPECT_EQ(report.counts.matches.created, kMatches);
    EXPECT_EQ(report.counts.goals.created, kGoals);
    EXPECT_EQ(report.counts.players.created, kPlayers);
    EXPECT_EQ(report.counts.created(), kRecords);
    EXPECT_EQ(report.counts.updated(), 0);
    EXPECT_EQ(report.skipped, 0U);
    EXPECT_GT(report.seasonId, 0);

    EXPECT_EQ(runColumn(report.runId, "status"), "SUCCEEDED");
    EXPECT_EQ(runColumn(report.runId, "created_count"), std::to_string(kRecords));
    EXPECT_EQ(runColumn(report.runId, "started_by_user_id"), std::to_string(userId));
    EXPECT_EQ(runColumn(report.runId, "dry_run"), "false");
    EXPECT_NE(runColumn(report.runId, "finished_at"), "<null>");
    EXPECT_EQ(count("SELECT count(*) FROM season_team"), kTeams);
}

TEST_F(ImporterTest, ImportedDataIsWhatOpenLigaDbSays) {
    const auto report = import();
    ASSERT_EQ(report.status, RunStatus::Succeeded) << report.error;

    const auto season = db()->execSqlSync(
        "SELECT s.name, s.start_date::text AS start_date, s.end_date::text AS end_date, s.status, "
        "       l.name AS league FROM season s JOIN league l ON l.id = s.league_id WHERE s.id = $1",
        report.seasonId);
    EXPECT_EQ(season[0]["league"].as<std::string>(), "1. Fußball-Bundesliga");
    EXPECT_EQ(season[0]["name"].as<std::string>(), "2024/25");
    EXPECT_EQ(season[0]["start_date"].as<std::string>(), "2024-08-23");
    EXPECT_EQ(season[0]["end_date"].as<std::string>(), "2024-08-25");
    EXPECT_EQ(season[0]["status"].as<std::string>(), "FINISHED");  // all 9 matches finished

    const auto match = db()->execSqlSync(
        "SELECT h.name AS home, a.name AS away, m.home_goals, m.away_goals, m.status, "
        "       to_char(m.kickoff_at AT TIME ZONE 'UTC', 'YYYY-MM-DD HH24:MI') AS kickoff "
        "FROM match m JOIN team h ON h.id = m.home_team_id JOIN team a ON a.id = m.away_team_id "
        "WHERE m.external_id = '72214'");
    EXPECT_EQ(match[0]["home"].as<std::string>(), "Borussia Mönchengladbach");
    EXPECT_EQ(match[0]["away"].as<std::string>(), "Bayer 04 Leverkusen");
    EXPECT_EQ(match[0]["home_goals"].as<int>(), 2);
    EXPECT_EQ(match[0]["away_goals"].as<int>(), 3);
    EXPECT_EQ(match[0]["kickoff"].as<std::string>(), "2024-08-23 18:30");  // UTC, not 20:30

    // The existing top-scorer query works on imported data: Kramaric scored 3 for Hoffenheim
    const auto scorers = run(repository::SeasonRepository(db()).findTopScorers(report.seasonId, 1));
    ASSERT_EQ(scorers.size(), 1U);
    EXPECT_EQ(scorers[0].lastName, "A. Kramaric");
    EXPECT_EQ(scorers[0].firstName, "");
    EXPECT_EQ(scorers[0].team.name, "TSG Hoffenheim");
    EXPECT_EQ(scorers[0].goals, 3);
}

// ===== Idempotency: the reason for external ids =========================================

TEST_F(ImporterTest, ReimportChangesNothing) {
    ASSERT_EQ(import().status, RunStatus::Succeeded);
    const auto matchIds = idsOf("match");
    const auto goalIds = idsOf("match_event");
    const auto teamIds = idsOf("team");

    const auto second = import();
    ASSERT_EQ(second.status, RunStatus::Succeeded) << second.error;
    EXPECT_EQ(second.counts.created(), 0);
    EXPECT_EQ(second.counts.updated(), 0);
    EXPECT_EQ(second.counts.unchanged(), kRecords);
    EXPECT_EQ(idsOf("match"), matchIds);  // same rows, same ids: nothing deleted and re-created
    EXPECT_EQ(idsOf("match_event"), goalIds);
    EXPECT_EQ(idsOf("team"), teamIds);
    EXPECT_EQ(count("SELECT count(*) FROM club"), kTeams);  // clubs not duplicated either
}

TEST_F(ImporterTest, CorrectionsAreUpdatedInPlace) {
    ASSERT_EQ(import().status, RunStatus::Succeeded);
    const auto matchIds = idsOf("match");

    // OpenLigaDB corrects: Wirtz' 90+11 penalty was disallowed (2-2), and the kickoff
    // of Leipzig - Bochum moves by an hour
    auto& corrected = matchById(source.data, "72214");
    corrected.goals.pop_back();
    corrected.awayGoals = 2;
    matchById(source.data, "72215").kickoff += 1h;

    const auto report = import();
    ASSERT_EQ(report.status, RunStatus::Succeeded) << report.error;
    EXPECT_EQ(report.counts.matches.updated, 2);
    EXPECT_EQ(report.counts.matches.unchanged, kMatches - 2);
    EXPECT_EQ(report.counts.goalsRemoved, 1);
    EXPECT_EQ(report.counts.goals.unchanged, kGoals - 1);
    EXPECT_EQ(report.counts.created(), 0);
    EXPECT_EQ(idsOf("match"), matchIds);
    EXPECT_EQ(count("SELECT count(*) FROM match_event WHERE external_id = '116414'"), 0);
    EXPECT_EQ(count("SELECT away_goals FROM match WHERE external_id = '72214'"), 2);
    // The player row of a removed goal stays: players are not deleted by an import
    EXPECT_EQ(count("SELECT count(*) FROM player"), kPlayers);
}

TEST_F(ImporterTest, RejectedGoalListLeavesStoredGoalsAlone) {
    ASSERT_EQ(import().status, RunStatus::Succeeded);
    // Next time the source's goal list for this match is broken -> parser drops it
    auto& match = matchById(source.data, "72214");
    match.goals.clear();
    match.goalsComplete = false;
    const auto report = import();
    ASSERT_EQ(report.status, RunStatus::Succeeded) << report.error;
    EXPECT_EQ(report.counts.goalsRemoved, 0);  // NOT "synced" to an empty list
    EXPECT_EQ(count("SELECT count(*) FROM match_event e JOIN match m ON m.id = e.match_id "
                    "WHERE m.external_id = '72214'"),
              5);
}

// What happens with the 15 matches from the first real import: the result arrives
// first, the scorers later (OpenLigaDB fills them in, or our parser learns a case).
// The next import adds exactly those goals and touches nothing else.
TEST_F(ImporterTest, ALaterImportAddsGoalsThatWereRejectedBefore) {
    auto& match = matchById(source.data, "72214");
    const auto complete = match.goals;
    match.goals.clear();
    match.goalsComplete = false;
    ASSERT_EQ(import().counts.goals.created, kGoals - 5);

    match.goals = complete;
    match.goalsComplete = true;
    const auto report = import();
    ASSERT_EQ(report.status, RunStatus::Succeeded) << report.error;
    EXPECT_EQ(report.counts.goals.created, 5);
    EXPECT_EQ(report.counts.goals.unchanged, kGoals - 5);
    EXPECT_EQ(report.counts.matches.updated, 0);  // the result was right all along
    EXPECT_EQ(report.counts.updated(), 0);
}

TEST_F(ImporterTest, DryRunCountsEverythingAndWritesNothing) {
    const auto report = import(true);
    ASSERT_EQ(report.status, RunStatus::Succeeded) << report.error;
    EXPECT_EQ(report.counts.created(), kRecords);  // exactly what a real run would do
    EXPECT_EQ(report.seasonId, 0);
    EXPECT_EQ(importedRows(), 0);
    EXPECT_EQ(count("SELECT count(*) FROM club"), 0);
    EXPECT_EQ(runColumn(report.runId, "dry_run"), "true");
    EXPECT_EQ(runColumn(report.runId, "status"), "SUCCEEDED");  // the run record itself stays
    EXPECT_EQ(import().counts.created(), kRecords);             // a real run afterwards
}

// ===== Hand-made data is never changed ===================================================

TEST_F(ImporterTest, HandMadeClubIsReusedButHandMadeTeamIsNeverTakenOver) {
    const auto bayernClub = data().club("FC Bayern München", "München");
    const auto handMadeTeam = data().team(data().club("FC St. Pauli", "Hamburg"), "FC St. Pauli");

    const auto report = import();
    ASSERT_EQ(report.status, RunStatus::Succeeded) << report.error;
    // Bayern: the existing club is used for the imported team, city untouched
    EXPECT_EQ(count("SELECT club_id FROM team WHERE external_id = '40'"), bayernClub);
    EXPECT_EQ(db()->execSqlSync("SELECT city FROM club WHERE id = $1", bayernClub)[0]["city"]
                  .as<std::string>(),
              "München");
    // St. Pauli: a hand-made team of that name exists -> skipped, and so is its match
    EXPECT_EQ(count("SELECT count(*) FROM team WHERE external_id = '98'"), 0);
    EXPECT_EQ(count("SELECT count(*) FROM team WHERE id = " + std::to_string(handMadeTeam) +
                    " AND external_source IS NULL"),
              1);
    EXPECT_EQ(report.counts.teams.created, kTeams - 1);
    EXPECT_EQ(report.counts.matches.created, kMatches - 1);
    EXPECT_EQ(report.skipped, 2U);
    EXPECT_EQ(
        count("SELECT count(*) FROM import_issue WHERE run_id = " + std::to_string(report.runId)),
        2);
    EXPECT_EQ(count("SELECT count(*) FROM import_issue WHERE external_id = '98' AND reason LIKE "
                    "'%hand-made%'"),
              1);
}

TEST_F(ImporterTest, HandMadeEventsOfAnImportedMatchSurviveReimports) {
    ASSERT_EQ(import().status, RunStatus::Succeeded);
    const auto matchId = count("SELECT id FROM match WHERE external_id = '72214'");
    const auto teamId = count("SELECT id FROM team WHERE external_id = '87'");
    const auto player = data().player("Hand", "Made");
    db()->execSqlSync(
        "INSERT INTO match_event (match_id, player_id, team_id, type, minute) "
        "VALUES ($1, $2, $3, 'YELLOW', 33)",
        matchId, player, teamId);

    matchById(source.data, "72214").goals.pop_back();  // forces a goal sync for this match
    matchById(source.data, "72214").awayGoals = 2;
    ASSERT_EQ(import().status, RunStatus::Succeeded);
    EXPECT_EQ(count("SELECT count(*) FROM match_event WHERE type = 'YELLOW'"), 1);
}

TEST_F(ImporterTest, HandMadeLeagueWithTheSameNameFailsTheImport) {
    db()->execSqlSync("INSERT INTO league (name) VALUES ('1. Fußball-Bundesliga')");
    const auto report = import();
    EXPECT_EQ(report.status, RunStatus::Failed);
    EXPECT_NE(report.error.find("another league named"), std::string::npos) << report.error;
    EXPECT_EQ(count("SELECT count(*) FROM league"), 1);  // only the hand-made one
    EXPECT_EQ(count("SELECT count(*) FROM team"), 0);
}

// ===== All or nothing ====================================================================

TEST_F(ImporterTest, DatabaseErrorRollsBackEverything) {
    // Sneak a value past the parser that the database rejects (CHECK minute 1-130).
    // The last match in id order -> most of the import is already written when it fails.
    matchById(source.data, "72222").goals.back().minute = 131;
    const auto report = import();
    EXPECT_EQ(report.status, RunStatus::Failed);
    EXPECT_NE(runColumn(report.runId, "error"), "<null>");
    EXPECT_EQ(importedRows(), 0);
    EXPECT_EQ(report.counts.created(), 0);  // a failed run reports no changes
}

// Not a database error but OUR exception in the middle of the transaction. Drogon
// would commit what was written so far if we did not roll back explicitly.
TEST_F(ImporterTest, OwnErrorMidwayRollsBackEverything) {
    matchById(source.data, "72222").goals.back().playerTeamExternalId =
        "424242";  // not in the season
    const auto report = import();
    EXPECT_EQ(report.status, RunStatus::Failed);
    EXPECT_NE(report.error.find("unknown team or player"), std::string::npos) << report.error;
    EXPECT_EQ(importedRows(), 0);
    EXPECT_EQ(count("SELECT count(*) FROM club"), 0);
}

TEST_F(ImporterTest, SourceFailureIsRecorded) {
    source.failWith = [] {
        throw FetchError(FetchError::Kind::Timeout, "timeout for /x after 3 attempts", 3);
    };
    const auto report = import();
    EXPECT_EQ(report.status, RunStatus::Failed);
    EXPECT_EQ(runColumn(report.runId, "status"), "FAILED");
    EXPECT_EQ(runColumn(report.runId, "error"), "timeout for /x after 3 attempts");
    EXPECT_EQ(importedRows(), 0);
}

// ===== Bookkeeping =======================================================================

TEST_F(ImporterTest, OnlyOneImportPerLeagueAndSeasonAtATime) {
    Importer importer(db(), source);
    const auto request = requestFor(2024);
    const auto first = importer.begin(request);
    EXPECT_THROW((void)importer.begin(request), ImportAlreadyRunning);
    EXPECT_NO_THROW((void)importer.begin(requestFor(2023)));  // other season: fine

    (void)importer.complete(first, request);
    EXPECT_NO_THROW((void)importer.begin(request));  // finished -> may start again
}

TEST_F(ImporterTest, AnImportLeftRunningByACrashDoesNotBlockForever) {
    const auto stale = count(
        "INSERT INTO import_run (source, league_shortcut, season_year, started_at) "
        "VALUES ('openligadb', 'bl1', 2024, now() - interval '2 hours') RETURNING id");
    const auto report = import();
    EXPECT_EQ(report.status, RunStatus::Succeeded) << report.error;
    EXPECT_EQ(runColumn(stale, "status"), "FAILED");
    EXPECT_NE(runColumn(stale, "error").find("interrupted"), std::string::npos);

    // ... but a RECENT running import still blocks
    db()->execSqlSync(
        "INSERT INTO import_run (source, league_shortcut, season_year) VALUES ('openligadb', "
        "'bl1', 2024)");
    Importer importer(db(), source);
    EXPECT_THROW((void)importer.begin(requestFor(2024)), ImportAlreadyRunning);
}

TEST_F(ImporterTest, SkippedRecordsAreStoredAsIssuesUpToALimit) {
    for (int i = 0; i < 1'005; ++i) {
        source.data.issues.push_back({std::to_string(i), "reason " + std::to_string(i)});
    }
    const auto report = import();
    ASSERT_EQ(report.status, RunStatus::Succeeded) << report.error;
    EXPECT_EQ(report.skipped, 1'005U);
    EXPECT_EQ(runColumn(report.runId, "skipped_count"), "1005");
    EXPECT_EQ(count("SELECT count(*) FROM import_issue"), 1'001);  // 1000 + "... and 5 more"
    EXPECT_EQ(count("SELECT count(*) FROM import_issue WHERE reason LIKE '%and 5 more%'"), 1);
}

TEST_F(ImporterTest, LongErrorsAreCutWithoutBreakingUtf8) {
    // "x" + 2-byte characters: byte 2000 falls in the MIDDLE of a "ü". (The first version
    // had no "x": byte 2000 was a character boundary by luck, and a plain byte cut passed.)
    std::string error = "x";
    for (int i = 0; i < 1'500; ++i) {
        error += "ü";
    }
    source.failWith = [error] { throw InvalidSourceData(error); };
    const auto report = import();
    EXPECT_EQ(runColumn(report.runId, "status"), "FAILED");  // the write itself did not fail
    EXPECT_EQ(count("SELECT octet_length(error) FROM import_run WHERE id = " +
                    std::to_string(report.runId)),
              1'999);  // the half "ü" at the end was dropped
}

// Two seasons of the same league share the league row, all 18 teams and most players.
// Without the import lock this failed about 1 run in 10 (both inserted the league at the
// same moment -> unique violation on league.name, which ON CONFLICT does not cover).
// Repeated 5 times to make a race visible.
TEST_F(ImporterTest, TwoSeasonsSharingTeamsCanBeImportedAtTheSameTime) {
    FakeSource previousYear;
    previousYear.data.seasonYear = 2023;
    previousYear.data.seasonExternalId = "4740";
    for (auto& match : previousYear.data.matches) {
        match.externalId = "9" + match.externalId;
        match.kickoff -= std::chrono::days{364};
        for (auto& goal : match.goals) {
            goal.externalId = "9" + goal.externalId;
        }
    }
    for (int round = 0; round < 5; ++round) {
        testing::TestDatabase::instance().truncateAll();
        ImportReport a;
        ImportReport b;
        {
            std::jthread first([&] { a = Importer(db(), source).run(requestFor(2024)); });
            std::jthread second([&] { b = Importer(db(), previousYear).run(requestFor(2023)); });
        }
        ASSERT_EQ(a.status, RunStatus::Succeeded) << "round " << round << ": " << a.error;
        ASSERT_EQ(b.status, RunStatus::Succeeded) << "round " << round << ": " << b.error;
        ASSERT_EQ(count("SELECT count(*) FROM team"), kTeams);
        ASSERT_EQ(count("SELECT count(*) FROM season"), 2);
        ASSERT_EQ(count("SELECT count(*) FROM match"), 2 * kMatches);
        ASSERT_EQ(count("SELECT count(*) FROM season_team"), 2 * kTeams);
    }
}

}  // namespace
}  // namespace matchday::importer
