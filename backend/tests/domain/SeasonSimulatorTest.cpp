#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <vector>

#include "domain/FixtureGenerator.hpp"
#include "domain/SeasonSimulator.hpp"

using matchday::domain::generateDoubleRoundRobin;
using matchday::domain::MatchResult;
using matchday::domain::RemainingFixture;
using matchday::domain::simulateSeason;
using matchday::domain::SimulationInput;
using matchday::domain::SimulationResult;
using matchday::domain::TeamOutcome;

namespace {

const TeamOutcome& outcomeOf(const SimulationResult& result, std::int64_t teamId) {
    for (const auto& team : result.teams) {
        if (team.teamId == teamId) {
            return team;
        }
    }
    throw std::logic_error("team not in result");
}

// A whole double round robin still to be played
SimulationInput freshSeason(const std::vector<std::int64_t>& teamIds) {
    SimulationInput input;
    input.teamIds = teamIds;
    for (const auto& fixture : generateDoubleRoundRobin(teamIds)) {
        input.remaining.push_back(
            {.homeTeamId = fixture.homeTeamId, .awayTeamId = fixture.awayTeamId});
    }
    return input;
}

MatchResult result(std::int64_t home, std::int64_t away, int homeGoals, int awayGoals) {
    return {.homeTeamId = home, .awayTeamId = away, .homeGoals = homeGoals, .awayGoals = awayGoals};
}

}  // namespace

// ---------------------------------------------------------------- probabilities are consistent

TEST(SeasonSimulator, EachTeamsPositionProbabilitiesAddUpToOne) {
    const auto simulation = simulateSeason(freshSeason({1, 2, 3, 4, 5, 6}), 2000, 42);

    ASSERT_EQ(simulation.teams.size(), 6U);
    for (const auto& team : simulation.teams) {
        ASSERT_EQ(team.positionProbabilities.size(), 6U);
        double total = 0.0;
        for (const double p : team.positionProbabilities) {
            total += p;
        }
        EXPECT_NEAR(total, 1.0, 1e-9) << "team " << team.teamId;
    }
}

TEST(SeasonSimulator, EveryPositionIsTakenByExactlyOneTeam) {
    const auto simulation = simulateSeason(freshSeason({1, 2, 3, 4, 5, 6}), 2000, 42);

    ASSERT_EQ(simulation.teams.size(), 6U);
    for (std::size_t position = 0; position < 6; ++position) {
        double total = 0.0;
        for (const auto& team : simulation.teams) {
            total += team.positionProbabilities[position];
        }
        EXPECT_NEAR(total, 1.0, 1e-9) << "position " << position + 1;
    }
}

TEST(SeasonSimulator, TitleAndRelegationProbabilitiesAddUpCorrectly) {
    auto input = freshSeason({1, 2, 3, 4, 5, 6});
    input.relegationSpots = 2;
    const auto simulation = simulateSeason(input, 2000, 42);

    double titles = 0.0;
    double relegations = 0.0;
    for (const auto& team : simulation.teams) {
        titles += team.pTitle;
        relegations += team.pRelegation;
    }
    EXPECT_NEAR(titles, 1.0, 1e-9);       // exactly one champion per season
    EXPECT_NEAR(relegations, 2.0, 1e-9);  // exactly two relegated teams per season
}

// ---------------------------------------------------------------- reproducibility

TEST(SeasonSimulator, SameSeedGivesExactlyTheSameResult) {
    const auto input = freshSeason({1, 2, 3, 4});
    const auto a = simulateSeason(input, 1000, 7);
    const auto b = simulateSeason(input, 1000, 7);

    ASSERT_EQ(a.teams.size(), b.teams.size());
    for (std::size_t i = 0; i < a.teams.size(); ++i) {
        EXPECT_EQ(a.teams[i].teamId, b.teams[i].teamId);
        EXPECT_EQ(a.teams[i].positionProbabilities, b.teams[i].positionProbabilities);
    }
}

TEST(SeasonSimulator, DifferentSeedsGiveSlightlyDifferentResults) {
    const auto input = freshSeason({1, 2, 3, 4});
    const auto a = simulateSeason(input, 1000, 7);
    const auto b = simulateSeason(input, 1000, 8);

    EXPECT_NE(outcomeOf(a, 1).positionProbabilities, outcomeOf(b, 1).positionProbabilities);
}

// ---------------------------------------------------------------- football logic

TEST(SeasonSimulator, FinishedSeasonGivesCertainties) {
    // No fixtures left: the final table is already known, so every probability is 0 or 1
    SimulationInput input;
    input.teamIds = {1, 2, 3};
    input.relegationSpots = 1;
    input.playedResults = {result(1, 2, 2, 0), result(2, 3, 1, 0), result(1, 3, 3, 1)};
    // Final table: 1 (6 pts), 2 (3 pts), 3 (0 pts)

    const auto simulation = simulateSeason(input, 100, 1);

    EXPECT_DOUBLE_EQ(outcomeOf(simulation, 1).pTitle, 1.0);
    EXPECT_DOUBLE_EQ(outcomeOf(simulation, 3).pRelegation, 1.0);
    EXPECT_DOUBLE_EQ(outcomeOf(simulation, 2).positionProbabilities[1], 1.0);
    EXPECT_DOUBLE_EQ(outcomeOf(simulation, 1).expectedPoints, 6.0);
}

TEST(SeasonSimulator, MathematicallyDecidedTitleIsCertain) {
    // Team 1 leads by 9 points with one match (max 3 points) left for everyone
    SimulationInput input;
    input.teamIds = {1, 2, 3, 4};
    input.playedResults = {result(1, 2, 1, 0), result(1, 3, 1, 0), result(1, 4, 1, 0),
                           result(2, 3, 0, 0), result(3, 4, 0, 0), result(4, 2, 0, 0)};
    input.remaining = {{.homeTeamId = 2, .awayTeamId = 1}, {.homeTeamId = 4, .awayTeamId = 3}};

    const auto simulation = simulateSeason(input, 2000, 3);

    EXPECT_DOUBLE_EQ(outcomeOf(simulation, 1).pTitle, 1.0);
}

TEST(SeasonSimulator, EqualTeamsHaveEqualChancesInTheLongRun) {
    // Four identical teams, the whole season ahead: each should win the title ~25% of the time
    const auto simulation = simulateSeason(freshSeason({1, 2, 3, 4}), 40'000, 2026);

    for (const auto& team : simulation.teams) {
        EXPECT_NEAR(team.pTitle, 0.25, 0.015) << "team " << team.teamId;
    }
}

TEST(SeasonSimulator, LeaderWithBetterRatingIsTheFavourite) {
    // Team 1 has already beaten everyone clearly; the second half is still to play
    SimulationInput input;
    input.teamIds = {1, 2, 3, 4};
    input.playedResults = {result(1, 2, 3, 0), result(3, 1, 0, 2), result(1, 4, 4, 1),
                           result(2, 3, 1, 1), result(4, 2, 0, 1), result(3, 4, 2, 2)};
    input.remaining = {{.homeTeamId = 2, .awayTeamId = 1}, {.homeTeamId = 1, .awayTeamId = 3},
                       {.homeTeamId = 4, .awayTeamId = 1}, {.homeTeamId = 3, .awayTeamId = 2},
                       {.homeTeamId = 2, .awayTeamId = 4}, {.homeTeamId = 4, .awayTeamId = 3}};

    const auto simulation = simulateSeason(input, 10'000, 11);

    EXPECT_EQ(simulation.teams.front().teamId, 1);  // sorted by average position
    EXPECT_GT(outcomeOf(simulation, 1).pTitle, 0.8);
}

TEST(SeasonSimulator, ExpectedPointsStayWithinWhatIsPossible) {
    SimulationInput input = freshSeason({1, 2, 3, 4});
    const auto simulation = simulateSeason(input, 2000, 5);

    for (const auto& team : simulation.teams) {
        EXPECT_GE(team.expectedPoints, 0.0);
        EXPECT_LE(team.expectedPoints, 18.0);  // 6 matches * 3 points
    }
}

// ---------------------------------------------------------------- invalid input

TEST(SeasonSimulator, ThrowsForNonPositiveIterations) {
    EXPECT_THROW((void)simulateSeason(freshSeason({1, 2}), 0, 1), std::invalid_argument);
}

TEST(SeasonSimulator, ThrowsForTooManyRelegationSpots) {
    auto input = freshSeason({1, 2, 3});
    input.relegationSpots = 4;
    EXPECT_THROW((void)simulateSeason(input, 10, 1), std::invalid_argument);
}

TEST(SeasonSimulator, ThrowsForUnknownTeamInRemainingFixtures) {
    auto input = freshSeason({1, 2});
    input.remaining.push_back({.homeTeamId = 1, .awayTeamId = 99});
    EXPECT_THROW((void)simulateSeason(input, 10, 1), std::invalid_argument);
}

// ---------------------------------------------------------------- threads

namespace {

void expectIdentical(const SimulationResult& a, const SimulationResult& b) {
    ASSERT_EQ(a.teams.size(), b.teams.size());
    for (std::size_t i = 0; i < a.teams.size(); ++i) {
        EXPECT_EQ(a.teams[i].teamId, b.teams[i].teamId);
        // Exact equality on purpose: integer counters make the merge order irrelevant
        EXPECT_EQ(a.teams[i].expectedPoints, b.teams[i].expectedPoints);
        EXPECT_EQ(a.teams[i].averagePosition, b.teams[i].averagePosition);
        EXPECT_EQ(a.teams[i].positionProbabilities, b.teams[i].positionProbabilities);
    }
}

}  // namespace

TEST(SeasonSimulator, ResultDoesNotDependOnTheNumberOfThreads) {
    const auto input = freshSeason({1, 2, 3, 4, 5, 6});
    // 4'500 = 4 full chunks + one half chunk
    const auto oneThread = simulateSeason(input, 4'500, 42, 1);
    for (const unsigned threads : {2U, 3U, 4U, 8U, 0U}) {
        SCOPED_TRACE(threads);
        expectIdentical(oneThread, simulateSeason(input, 4'500, 42, threads));
    }
}

TEST(SeasonSimulator, MoreThreadsThanChunksIsFine) {
    const auto input = freshSeason({1, 2, 3, 4});
    const auto result = simulateSeason(input, 10, 1, 64);  // 1 chunk, 64 threads asked
    EXPECT_EQ(result.iterations, 10);
    double sum = 0.0;
    for (const auto& team : result.teams) {
        sum += team.pTitle;
    }
    EXPECT_NEAR(sum, 1.0, 1e-12);
}
