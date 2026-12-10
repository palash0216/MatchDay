#include <gtest/gtest.h>

#include <cstdint>
#include <stdexcept>
#include <vector>

#include "domain/LeagueTable.hpp"

using matchday::domain::computeStandings;
using matchday::domain::MatchResult;
using matchday::domain::StandingRow;

namespace {

// Team ids in the order of the table, e.g. {4, 2, 1, 3}
std::vector<std::int64_t> order(const std::vector<StandingRow>& table) {
    std::vector<std::int64_t> ids;
    ids.reserve(table.size());
    for (const auto& row : table) {
        ids.push_back(row.teamId);
    }
    return ids;
}

const StandingRow& rowOf(const std::vector<StandingRow>& table, std::int64_t teamId) {
    for (const auto& row : table) {
        if (row.teamId == teamId) {
            return row;
        }
    }
    throw std::logic_error("team not in table");
}

}  // namespace

// ---------------------------------------------------------------- counting

TEST(LeagueTable, TeamsWithoutMatchesAppearWithZeros) {
    const auto table = computeStandings({3, 1, 2}, {});

    ASSERT_EQ(table.size(), 3U);
    for (const auto& row : table) {
        EXPECT_EQ(row.played, 0);
        EXPECT_EQ(row.points(), 0);
    }
    EXPECT_EQ(order(table), (std::vector<std::int64_t>{1, 2, 3}));  // rule 5: id ascending
}

TEST(LeagueTable, WinGivesThreePointsAndLossGivesNone) {
    const auto table = computeStandings(
        {1, 2}, {{.homeTeamId = 1, .awayTeamId = 2, .homeGoals = 2, .awayGoals = 1}});

    const auto& winner = rowOf(table, 1);
    EXPECT_EQ(winner.played, 1);
    EXPECT_EQ(winner.won, 1);
    EXPECT_EQ(winner.goalsFor, 2);
    EXPECT_EQ(winner.goalsAgainst, 1);
    EXPECT_EQ(winner.points(), 3);

    const auto& loser = rowOf(table, 2);
    EXPECT_EQ(loser.played, 1);
    EXPECT_EQ(loser.lost, 1);
    EXPECT_EQ(loser.goalsFor, 1);
    EXPECT_EQ(loser.goalsAgainst, 2);
    EXPECT_EQ(loser.points(), 0);
}

TEST(LeagueTable, AwayWinCountsForTheAwayTeam) {
    const auto table = computeStandings(
        {1, 2}, {{.homeTeamId = 1, .awayTeamId = 2, .homeGoals = 0, .awayGoals = 3}});

    EXPECT_EQ(rowOf(table, 2).won, 1);
    EXPECT_EQ(rowOf(table, 2).points(), 3);
    EXPECT_EQ(rowOf(table, 1).lost, 1);
}

TEST(LeagueTable, DrawGivesOnePointEach) {
    const auto table = computeStandings(
        {1, 2}, {{.homeTeamId = 1, .awayTeamId = 2, .homeGoals = 1, .awayGoals = 1}});

    EXPECT_EQ(rowOf(table, 1).drawn, 1);
    EXPECT_EQ(rowOf(table, 1).points(), 1);
    EXPECT_EQ(rowOf(table, 2).drawn, 1);
    EXPECT_EQ(rowOf(table, 2).points(), 1);
}

TEST(LeagueTable, AccumulatesOverSeveralMatches) {
    const std::vector<MatchResult> results = {
        {.homeTeamId = 1, .awayTeamId = 2, .homeGoals = 3, .awayGoals = 0},
        {.homeTeamId = 3, .awayTeamId = 1, .homeGoals = 2, .awayGoals = 2},
        {.homeTeamId = 1, .awayTeamId = 3, .homeGoals = 0, .awayGoals = 1},
    };

    const auto table = computeStandings({1, 2, 3}, results);
    const auto& team1 = rowOf(table, 1);

    EXPECT_EQ(team1.played, 3);
    EXPECT_EQ(team1.won, 1);
    EXPECT_EQ(team1.drawn, 1);
    EXPECT_EQ(team1.lost, 1);
    EXPECT_EQ(team1.goalsFor, 5);
    EXPECT_EQ(team1.goalsAgainst, 3);
    EXPECT_EQ(team1.goalDifference(), 2);
    EXPECT_EQ(team1.points(), 4);
}

// ---------------------------------------------------------------- ranking

TEST(LeagueTable, PositionsAreNumberedFromOne) {
    const auto table = computeStandings(
        {1, 2, 3}, {{.homeTeamId = 2, .awayTeamId = 3, .homeGoals = 1, .awayGoals = 0}});

    ASSERT_EQ(table.size(), 3U);
    EXPECT_EQ(table[0].position, 1);
    EXPECT_EQ(table[1].position, 2);
    EXPECT_EQ(table[2].position, 3);
}

TEST(LeagueTable, Rule1_MorePointsRankHigher) {
    const std::vector<MatchResult> results = {
        {.homeTeamId = 3, .awayTeamId = 1, .homeGoals = 1, .awayGoals = 0},  // 3: 3 pts
        {.homeTeamId = 2, .awayTeamId = 1, .homeGoals = 0, .awayGoals = 0},  // 2: 1 pt, 1: 1 pt
        {.homeTeamId = 3, .awayTeamId = 2, .homeGoals = 0, .awayGoals = 0},  // 3: 4 pts, 2: 2 pts
    };

    EXPECT_EQ(order(computeStandings({1, 2, 3}, results)), (std::vector<std::int64_t>{3, 2, 1}));
}

TEST(LeagueTable, Rule2_EqualPointsBetterGoalDifferenceRanksHigher) {
    const std::vector<MatchResult> results = {
        {.homeTeamId = 1, .awayTeamId = 3, .homeGoals = 1, .awayGoals = 0},  // 1: +1
        {.homeTeamId = 2, .awayTeamId = 4, .homeGoals = 4, .awayGoals = 0},  // 2: +4
    };

    const auto table = computeStandings({1, 2, 3, 4}, results);

    ASSERT_EQ(table.size(), 4U);  // stop here if the table is empty: table[0] would crash
    EXPECT_EQ(table[0].teamId, 2);
    EXPECT_EQ(table[1].teamId, 1);
}

TEST(LeagueTable, Rule3_EqualPointsAndGoalDifferenceMoreGoalsRankHigher) {
    const std::vector<MatchResult> results = {
        {.homeTeamId = 1, .awayTeamId = 3, .homeGoals = 1, .awayGoals = 0},  // 1: +1, 1 goal
        {.homeTeamId = 2, .awayTeamId = 4, .homeGoals = 3, .awayGoals = 2},  // 2: +1, 3 goals
    };

    const auto table = computeStandings({1, 2, 3, 4}, results);

    ASSERT_EQ(table.size(), 4U);  // stop here if the table is empty: table[0] would crash
    EXPECT_EQ(table[0].teamId, 2);
    EXPECT_EQ(table[1].teamId, 1);
}

TEST(LeagueTable, Rule4_HeadToHeadDecidesBetweenTwoTiedTeams) {
    const std::vector<MatchResult> results = {
        {.homeTeamId = 2, .awayTeamId = 1, .homeGoals = 1, .awayGoals = 0},  // 2 beats 1
        {.homeTeamId = 1, .awayTeamId = 3, .homeGoals = 1, .awayGoals = 0},
        {.homeTeamId = 4, .awayTeamId = 2, .homeGoals = 1, .awayGoals = 0},
    };
    // Overall: 4 → 3 pts, +1 | 1 and 2 → 3 pts, GD 0, 1 goal each | 3 → 0 pts.
    // 1 and 2 are tied on rules 1-3, and 2 won their direct match.

    EXPECT_EQ(order(computeStandings({1, 2, 3, 4}, results)),
              (std::vector<std::int64_t>{4, 2, 1, 3}));
}

TEST(LeagueTable, Rule4_ThreeWayTieUsesMiniTableOfOnlyTheTiedTeams) {
    const std::vector<MatchResult> results = {
        // Between the three tied teams 1, 2, 3:
        {.homeTeamId = 1, .awayTeamId = 2, .homeGoals = 3, .awayGoals = 0},
        {.homeTeamId = 2, .awayTeamId = 3, .homeGoals = 1, .awayGoals = 0},
        {.homeTeamId = 3, .awayTeamId = 1, .homeGoals = 1, .awayGoals = 0},
        // Against team 4 (must NOT count for head-to-head):
        {.homeTeamId = 1, .awayTeamId = 4, .homeGoals = 3, .awayGoals = 2},
        {.homeTeamId = 2, .awayTeamId = 4, .homeGoals = 5, .awayGoals = 0},
        {.homeTeamId = 3, .awayTeamId = 4, .homeGoals = 5, .awayGoals = 2},
    };
    // Overall: 1, 2, 3 all have 6 pts, GD +3, 6 goals → tied on rules 1-3.
    // Mini table (only matches among 1, 2, 3): all 3 pts;
    //   GD: team 1 = +2, team 3 = 0, team 2 = -2  →  order 1, 3, 2.

    EXPECT_EQ(order(computeStandings({1, 2, 3, 4}, results)),
              (std::vector<std::int64_t>{1, 3, 2, 4}));
}

TEST(LeagueTable, Rule5_CompletelyEqualTeamsAreOrderedByTeamId) {
    const std::vector<MatchResult> results = {
        {.homeTeamId = 7, .awayTeamId = 5, .homeGoals = 1, .awayGoals = 1},
    };

    EXPECT_EQ(order(computeStandings({7, 5}, results)), (std::vector<std::int64_t>{5, 7}));
}

// ---------------------------------------------------------------- invalid input

TEST(LeagueTable, ThrowsOnUnknownTeam) {
    EXPECT_THROW((void)computeStandings(
                     {1, 2}, {{.homeTeamId = 1, .awayTeamId = 99, .homeGoals = 1, .awayGoals = 0}}),
                 std::invalid_argument);
}

TEST(LeagueTable, ThrowsWhenATeamPlaysItself) {
    EXPECT_THROW((void)computeStandings(
                     {1, 2}, {{.homeTeamId = 1, .awayTeamId = 1, .homeGoals = 1, .awayGoals = 0}}),
                 std::invalid_argument);
}

TEST(LeagueTable, ThrowsOnNegativeGoals) {
    EXPECT_THROW((void)computeStandings(
                     {1, 2}, {{.homeTeamId = 1, .awayTeamId = 2, .homeGoals = -1, .awayGoals = 0}}),
                 std::invalid_argument);
}
