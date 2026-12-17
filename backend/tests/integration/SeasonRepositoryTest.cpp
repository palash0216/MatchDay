// SeasonRepository against a real PostgreSQL (issue #53).
// Includes regression tests for three bugs that were first found by hand.
#include <gtest/gtest.h>

#include <algorithm>
#include <future>
#include <vector>

#include "DatabaseTest.hpp"
#include "domain/FixtureGenerator.hpp"
#include "repository/SeasonRepository.hpp"

namespace matchday::testing {
namespace {

using repository::FixtureInsertOutcome;

constexpr const char* kFirstKickoff = "2026-08-08T15:00:00+02:00";  // Saturday, summer time

class SeasonRepositoryTest : public DatabaseTest {
protected:
    void SetUp() override {
        DatabaseTest::SetUp();
        if (!IsSkipped()) {
            seasons_.emplace(db());
        }
    }
    [[nodiscard]] const repository::SeasonRepository& seasons() const {
        return *seasons_;
    }

    // Double round robin for the season's teams, inserted through the repository
    [[nodiscard]] FixtureInsertOutcome generate(const SeasonData& season,
                                                int daysBetween = 7) const {
        return run(seasons().insertFixturesIfNone(season.seasonId,
                                                  domain::generateDoubleRoundRobin(season.teamIds),
                                                  kFirstKickoff, daysBetween));
    }

    [[nodiscard]] long long matchCount(std::int64_t seasonId) const {
        return count("SELECT count(*) FROM match WHERE season_id = " + std::to_string(seasonId));
    }

private:
    std::optional<repository::SeasonRepository> seasons_;
};

// ---------------------------------------------------------------- simple reads

TEST_F(SeasonRepositoryTest, FindTeamsReturnsOnlyTeamsOfThatSeason) {
    const auto season = data().season({.teams = 3});
    const auto other = data().season({.teams = 2});

    const auto teams = run(seasons().findTeams(season.seasonId));

    ASSERT_EQ(teams.size(), 3U);
    for (const auto& team : teams) {
        EXPECT_NE(std::ranges::find(season.teamIds, team.id), season.teamIds.end());
        EXPECT_EQ(std::ranges::find(other.teamIds, team.id), other.teamIds.end());
    }
}

TEST_F(SeasonRepositoryTest, RelegationSpotsOrNulloptForUnknownSeason) {
    const auto season = data().season({.teams = 2, .relegationSpots = 1});

    EXPECT_EQ(run(seasons().findRelegationSpots(season.seasonId)), 1);
    EXPECT_FALSE(run(seasons().findRelegationSpots(season.seasonId + 999)).has_value());
}

// Elo depends on the ORDER of results -> must be kickoff order, not insert order
TEST_F(SeasonRepositoryTest, FinishedResultsComeInKickoffOrderWithoutScheduledMatches) {
    const auto s = data().season({.teams = 3});
    const auto& t = s.teamIds;
    data().match(s.seasonId, 2, t[1], t[2], "2026-08-15T15:00:00+02:00", Score{3, 0});
    data().match(s.seasonId, 1, t[0], t[1], "2026-08-08T15:00:00+02:00", Score{1, 1});
    data().match(s.seasonId, 3, t[2], t[0], "2026-08-22T15:00:00+02:00");  // scheduled

    const auto results = run(seasons().findFinishedResults(s.seasonId));

    ASSERT_EQ(results.size(), 2U);
    EXPECT_EQ(results[0].homeTeamId, t[0]);  // played first
    EXPECT_EQ(results[1].homeTeamId, t[1]);
    EXPECT_EQ(results[1].homeGoals, 3);
}

TEST_F(SeasonRepositoryTest, ScheduledFixturesExcludeFinishedMatches) {
    const auto s = data().season({.teams = 3});
    const auto& t = s.teamIds;
    data().match(s.seasonId, 1, t[0], t[1], "2026-08-08T15:00:00+02:00", Score{2, 0});
    data().match(s.seasonId, 2, t[1], t[2], "2026-08-15T15:00:00+02:00");

    const auto fixtures = run(seasons().findScheduledFixtures(s.seasonId));

    ASSERT_EQ(fixtures.size(), 1U);
    EXPECT_EQ(fixtures[0].homeTeamId, t[1]);
    EXPECT_EQ(fixtures[0].awayTeamId, t[2]);
}

// ---------------------------------------------------------------- fixture generation

TEST_F(SeasonRepositoryTest, InsertFixturesCreatesTheWholeSchedule) {
    const auto season = data().season({.teams = 4});

    EXPECT_EQ(generate(season), FixtureInsertOutcome::Created);
    EXPECT_EQ(matchCount(season.seasonId), 12);  // 4 * 3
    EXPECT_EQ(run(seasons().findScheduledFixtures(season.seasonId)).size(), 12U);
}

TEST_F(SeasonRepositoryTest, SecondInsertIsRefusedAndChangesNothing) {
    const auto season = data().season({.teams = 4});
    ASSERT_EQ(generate(season), FixtureInsertOutcome::Created);

    EXPECT_EQ(generate(season), FixtureInsertOutcome::FixturesAlreadyExist);
    EXPECT_EQ(matchCount(season.seasonId), 12);
}

TEST_F(SeasonRepositoryTest, InsertForUnknownSeasonIsRefused) {
    const auto season = data().season({.teams = 2});
    SeasonData unknown = season;
    unknown.seasonId += 999;

    EXPECT_EQ(generate(unknown), FixtureInsertOutcome::SeasonNotFound);
    EXPECT_EQ(count("SELECT count(*) FROM match"), 0);
}

// Regression (Phase 4): three clicks on "generate" at the same moment.
// SELECT ... FOR UPDATE makes the 2nd and 3rd wait, then see the fixtures.
TEST_F(SeasonRepositoryTest, ParallelInsertsCreateTheScheduleExactlyOnce) {
    const auto season = data().season({.teams = 8});
    const auto attempt = [this, &season] { return generate(season); };

    std::vector<std::future<FixtureInsertOutcome>> attempts;
    attempts.reserve(3);
    for (int i = 0; i < 3; ++i) {
        attempts.push_back(std::async(std::launch::async, attempt));
    }
    int created = 0;
    int refused = 0;
    for (auto& outcome : attempts) {
        const auto result = outcome.get();
        created += result == FixtureInsertOutcome::Created ? 1 : 0;
        refused += result == FixtureInsertOutcome::FixturesAlreadyExist ? 1 : 0;
    }

    EXPECT_EQ(created, 1);
    EXPECT_EQ(refused, 2);
    EXPECT_EQ(matchCount(season.seasonId), 56);  // not 112 or 168
}

// Regression (Phase 4): kickoffs moved by one hour after the switch to winter time.
// Every matchday must stay at 15:00 Berlin wall-clock time.
TEST_F(SeasonRepositoryTest, KickoffStaysAtLocalTimeAcrossDaylightSavingChange) {
    const auto season = data().season({.teams = 4});
    ASSERT_EQ(generate(season, 30), FixtureInsertOutcome::Created);  // 6 matchdays, Aug-Jan

    EXPECT_EQ(count("SELECT count(*) FROM match WHERE to_char(kickoff_at AT TIME ZONE "
                    "'Europe/Berlin', 'HH24:MI') <> '15:00'"),
              0);

    // In UTC the hour changes: 13:00Z in summer (UTC+2), 14:00Z in winter (UTC+1)
    const auto page = run(seasons().findMatches(season.seasonId, std::nullopt, 100, 0));
    ASSERT_FALSE(page.items.empty());
    EXPECT_EQ(page.items.front().kickoffAt, "2026-08-08T13:00:00Z");  // matchday 1
    EXPECT_EQ(page.items.back().kickoffAt, "2027-01-05T14:00:00Z");   // matchday 6
}

// Regression (Phase 5): the fixtures must be visible the moment insert returns
// (Drogon commits asynchronously; without awaiting COMMIT a read could miss them).
TEST_F(SeasonRepositoryTest, FixturesAreVisibleImmediatelyAfterInsertReturns) {
    for (int round = 0; round < 20; ++round) {
        const auto season = data().season({.teams = 4});
        ASSERT_EQ(generate(season), FixtureInsertOutcome::Created);
        ASSERT_EQ(matchCount(season.seasonId), 12) << "round " << round;
    }
}

// ---------------------------------------------------------------- match list

// Regression (Phase 4): LIMIT/OFFSET bound as int failed with
// "insufficient data left in message" (int4 vs int8). Fixed with ::int casts.
TEST_F(SeasonRepositoryTest, MatchesArePaginatedWithTotal) {
    const auto season = data().season({.teams = 4});
    ASSERT_EQ(generate(season), FixtureInsertOutcome::Created);

    const auto page = run(seasons().findMatches(season.seasonId, std::nullopt, 5, 10));

    EXPECT_EQ(page.total, 12);         // all matches, not just this page
    EXPECT_EQ(page.items.size(), 2U);  // 12 - 10
    EXPECT_EQ(page.items.front().matchday, 6);
}

TEST_F(SeasonRepositoryTest, MatchesCanBeFilteredByMatchday) {
    const auto season = data().season({.teams = 4});
    ASSERT_EQ(generate(season), FixtureInsertOutcome::Created);

    const auto page = run(seasons().findMatches(season.seasonId, 3, 50, 0));

    EXPECT_EQ(page.total, 2);
    ASSERT_EQ(page.items.size(), 2U);
    for (const auto& match : page.items) {
        EXPECT_EQ(match.matchday, 3);
        EXPECT_EQ(match.status, "SCHEDULED");
        EXPECT_FALSE(match.homeGoals.has_value());
        EXPECT_FALSE(match.homeTeam.name.empty());
    }
}

// ---------------------------------------------------------------- top scorers

TEST_F(SeasonRepositoryTest, TopScorersShareRanksOnEqualGoals) {
    const auto s = data().season({.teams = 2});
    const auto& t = s.teamIds;
    const auto match =
        data().match(s.seasonId, 1, t[0], t[1], "2026-08-08T15:00:00+02:00", Score{5, 2});
    const auto anna = data().player("Anna", "Adler");
    const auto ben = data().player("Ben", "Berg");
    const auto cem = data().player("Cem", "Celik");
    const auto dana = data().player("Dana", "Dorn");
    for (const auto player : {anna, anna, ben, ben, cem, cem, dana}) {
        data().goal(match, player, t[0], 10);
    }

    const auto scorers = run(seasons().findTopScorers(s.seasonId, 10));

    ASSERT_EQ(scorers.size(), 4U);
    EXPECT_EQ(scorers[0].rank, 1);
    EXPECT_EQ(scorers[1].rank, 1);
    EXPECT_EQ(scorers[2].rank, 1);
    EXPECT_EQ(scorers[3].rank, 4);  // RANK(), not DENSE_RANK(): 1, 1, 1, 4
    EXPECT_EQ(scorers[3].lastName, "Dorn");
    EXPECT_EQ(scorers[0].goals, 2);
    EXPECT_EQ(scorers[0].lastName, "Adler");  // ties sorted by name
}

TEST_F(SeasonRepositoryTest, TopScorersRespectLimitAndIgnoreOtherSeasons) {
    const auto s = data().season({.teams = 2});
    const auto other = data().season({.teams = 2});
    const auto match = data().match(s.seasonId, 1, s.teamIds[0], s.teamIds[1],
                                    "2026-08-08T15:00:00+02:00", Score{2, 0});
    const auto otherMatch = data().match(other.seasonId, 1, other.teamIds[0], other.teamIds[1],
                                         "2026-08-08T15:00:00+02:00", Score{1, 0});
    data().goal(match, data().player("Eva", "Eck"), s.teamIds[0], 5);
    data().goal(match, data().player("Finn", "Falk"), s.teamIds[0], 50);
    data().goal(otherMatch, data().player("Gus", "Gans"), other.teamIds[0], 9);

    const auto scorers = run(seasons().findTopScorers(s.seasonId, 1));

    ASSERT_EQ(scorers.size(), 1U);
    EXPECT_NE(scorers[0].lastName, "Gans");
}

}  // namespace
}  // namespace matchday::testing
