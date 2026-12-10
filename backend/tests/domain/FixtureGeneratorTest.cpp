#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <set>
#include <stdexcept>
#include <tuple>
#include <utility>
#include <vector>

#include "domain/FixtureGenerator.hpp"

using matchday::domain::Fixture;
using matchday::domain::generateDoubleRoundRobin;

namespace {

std::vector<std::int64_t> teams(int count) {
    std::vector<std::int64_t> ids;
    for (int i = 1; i <= count; ++i) {
        ids.push_back(static_cast<std::int64_t>(i) *
                      10);  // 10, 20, 30, ... (ids don't have to be 1..n)
    }
    return ids;
}

int numberOfMatchdays(const std::vector<Fixture>& fixtures) {
    int highest = 0;
    for (const auto& fixture : fixtures) {
        highest = std::max(highest, fixture.matchday);
    }
    return highest;
}

}  // namespace

// ---------------------------------------------------------------- size

TEST(FixtureGenerator, TwoTeamsPlayOnceAtHomeAndOnceAway) {
    const auto fixtures = generateDoubleRoundRobin({1, 2});

    ASSERT_EQ(fixtures.size(), 2U);
    EXPECT_EQ(fixtures[0].matchday, 1);
    EXPECT_EQ(fixtures[1].matchday, 2);
    EXPECT_EQ(fixtures[0].homeTeamId, fixtures[1].awayTeamId);
    EXPECT_EQ(fixtures[0].awayTeamId, fixtures[1].homeTeamId);
}

TEST(FixtureGenerator, EvenTeamCountGivesCorrectNumberOfMatchesAndMatchdays) {
    const auto fixtures = generateDoubleRoundRobin(teams(8));

    EXPECT_EQ(fixtures.size(), 56U);             // 8 * 7 matches (every ordered pair once)
    EXPECT_EQ(numberOfMatchdays(fixtures), 14);  // 2 * (8 - 1)
}

TEST(FixtureGenerator, OddTeamCountAddsAByeMatchday) {
    const auto fixtures = generateDoubleRoundRobin(teams(5));

    EXPECT_EQ(fixtures.size(), 20U);             // 5 * 4
    EXPECT_EQ(numberOfMatchdays(fixtures), 10);  // 2 * 5: one team rests each matchday

    std::map<int, int> matchesPerMatchday;
    for (const auto& fixture : fixtures) {
        ++matchesPerMatchday[fixture.matchday];
    }
    for (const auto& [matchday, count] : matchesPerMatchday) {
        EXPECT_EQ(count, 2) << "matchday " << matchday;  // 4 of 5 teams play
    }
}

// ---------------------------------------------------------------- correctness (any team count)

class FixtureGeneratorProperties : public ::testing::TestWithParam<int> {};

TEST_P(FixtureGeneratorProperties, EveryPairMeetsTwiceOnceAtEachHome) {
    const auto ids = teams(GetParam());
    const auto fixtures = generateDoubleRoundRobin(ids);

    std::set<std::pair<std::int64_t, std::int64_t>> homeAway;  // (home, away)
    for (const auto& fixture : fixtures) {
        EXPECT_NE(fixture.homeTeamId, fixture.awayTeamId);
        const bool inserted = homeAway.insert({fixture.homeTeamId, fixture.awayTeamId}).second;
        EXPECT_TRUE(inserted) << fixture.homeTeamId << " vs " << fixture.awayTeamId
                              << " scheduled twice";
    }
    EXPECT_EQ(homeAway.size(), ids.size() * (ids.size() - 1));  // every ordered pair exists
}

TEST_P(FixtureGeneratorProperties, NoTeamPlaysTwiceOnTheSameMatchday) {
    const auto fixtures = generateDoubleRoundRobin(teams(GetParam()));
    ASSERT_FALSE(fixtures.empty());  // an empty result would pass the loop below "for free"

    std::set<std::pair<int, std::int64_t>> busy;  // (matchday, team)
    for (const auto& fixture : fixtures) {
        EXPECT_TRUE(busy.insert({fixture.matchday, fixture.homeTeamId}).second)
            << "team " << fixture.homeTeamId << " twice on matchday " << fixture.matchday;
        EXPECT_TRUE(busy.insert({fixture.matchday, fixture.awayTeamId}).second)
            << "team " << fixture.awayTeamId << " twice on matchday " << fixture.matchday;
    }
}

TEST_P(FixtureGeneratorProperties, SecondHalfMirrorsTheFirstHalf) {
    const auto fixtures = generateDoubleRoundRobin(teams(GetParam()));
    ASSERT_FALSE(fixtures.empty());
    const int half = numberOfMatchdays(fixtures) / 2;

    std::set<std::tuple<int, std::int64_t, std::int64_t>> firstHalf;  // (matchday, home, away)
    for (const auto& fixture : fixtures) {
        if (fixture.matchday <= half) {
            firstHalf.insert({fixture.matchday, fixture.homeTeamId, fixture.awayTeamId});
        }
    }
    for (const auto& fixture : fixtures) {
        if (fixture.matchday > half) {
            // matchday half + k must be matchday k with home and away swapped
            EXPECT_TRUE(firstHalf.contains(
                {fixture.matchday - half, fixture.awayTeamId, fixture.homeTeamId}))
                << "matchday " << fixture.matchday << ": " << fixture.homeTeamId << " vs "
                << fixture.awayTeamId << " is not a mirror of the first half";
        }
    }
}

INSTANTIATE_TEST_SUITE_P(TeamCounts, FixtureGeneratorProperties,
                         ::testing::Values(2, 3, 4, 5, 8, 9, 16));

// ---------------------------------------------------------------- fairness

TEST(FixtureGenerator, HomeAndAwayGamesAreBalancedInEachHalf) {
    const auto fixtures = generateDoubleRoundRobin(teams(8));
    ASSERT_FALSE(fixtures.empty());
    const int half = numberOfMatchdays(fixtures) / 2;

    std::map<std::int64_t, int> homeMinusAway;  // first half only
    for (const auto& fixture : fixtures) {
        if (fixture.matchday <= half) {
            ++homeMinusAway[fixture.homeTeamId];
            --homeMinusAway[fixture.awayTeamId];
        }
    }
    for (const auto& [team, balance] : homeMinusAway) {
        EXPECT_LE(std::abs(balance), 1) << "team " << team;
    }
}

// ---------------------------------------------------------------- invalid input

TEST(FixtureGenerator, ThrowsForFewerThanTwoTeams) {
    EXPECT_THROW((void)generateDoubleRoundRobin({}), std::invalid_argument);
    EXPECT_THROW((void)generateDoubleRoundRobin({1}), std::invalid_argument);
}

TEST(FixtureGenerator, ThrowsForDuplicateTeams) {
    EXPECT_THROW((void)generateDoubleRoundRobin({1, 2, 1}), std::invalid_argument);
}
