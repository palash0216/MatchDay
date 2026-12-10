#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <vector>

#include "domain/EloRating.hpp"

using matchday::domain::computeEloRatings;
using matchday::domain::EloConfig;
using matchday::domain::expectedScore;
using matchday::domain::MatchResult;

namespace {

MatchResult result(std::int64_t home, std::int64_t away, int homeGoals, int awayGoals) {
    return {.homeTeamId = home, .awayTeamId = away, .homeGoals = homeGoals, .awayGoals = awayGoals};
}

}  // namespace

// ---------------------------------------------------------------- expected score

TEST(EloExpectedScore, EqualRatingsGiveOneHalf) {
    EXPECT_DOUBLE_EQ(expectedScore(1500.0, 1500.0), 0.5);
}

TEST(EloExpectedScore, FourHundredPointsStrongerIsAboutNinetyOnePercent) {
    // 1 / (1 + 10^(-1)) = 1 / 1.1 = 0.909090...
    EXPECT_NEAR(expectedScore(1900.0, 1500.0), 1.0 / 1.1, 1e-12);
}

TEST(EloExpectedScore, BothSidesAddUpToOne) {
    EXPECT_NEAR(expectedScore(1620.0, 1480.0) + expectedScore(1480.0, 1620.0), 1.0, 1e-12);
}

// ---------------------------------------------------------------- rating updates

TEST(EloRatings, WithoutMatchesEveryTeamHasTheInitialRating) {
    const auto ratings = computeEloRatings({1, 2, 3}, {});

    ASSERT_EQ(ratings.size(), 3U);
    for (const auto& [team, rating] : ratings) {
        EXPECT_DOUBLE_EQ(rating, 1500.0) << "team " << team;
    }
}

TEST(EloRatings, WinBetweenEqualTeamsMovesHalfOfK) {
    // expected 0.5, actual 1  ->  change = 20 * (1 - 0.5) = 10
    const auto ratings = computeEloRatings({1, 2}, {result(1, 2, 2, 0)});

    EXPECT_DOUBLE_EQ(ratings.at(1), 1510.0);
    EXPECT_DOUBLE_EQ(ratings.at(2), 1490.0);
}

TEST(EloRatings, AwayWinMovesRatingTowardsTheAwayTeam) {
    const auto ratings = computeEloRatings({1, 2}, {result(1, 2, 0, 1)});

    EXPECT_DOUBLE_EQ(ratings.at(1), 1490.0);
    EXPECT_DOUBLE_EQ(ratings.at(2), 1510.0);
}

TEST(EloRatings, DrawBetweenEqualTeamsChangesNothing) {
    const auto ratings = computeEloRatings({1, 2}, {result(1, 2, 1, 1)});

    EXPECT_DOUBLE_EQ(ratings.at(1), 1500.0);
    EXPECT_DOUBLE_EQ(ratings.at(2), 1500.0);
}

TEST(EloRatings, AnUpsetMovesMoreThanAnExpectedWin) {
    const EloConfig config{.initialRating = 1500.0, .kFactor = 20.0};
    // First make team 1 strong: it beats team 3 three times.
    const std::vector<MatchResult> history = {result(1, 3, 1, 0), result(1, 3, 1, 0),
                                              result(1, 3, 1, 0)};

    auto favouriteWins = history;
    favouriteWins.push_back(result(1, 2, 1, 0));
    auto underdogWins = history;
    underdogWins.push_back(result(1, 2, 0, 1));

    const double gainOfFavourite = computeEloRatings({1, 2, 3}, favouriteWins, config).at(1) -
                                   computeEloRatings({1, 2, 3}, history, config).at(1);
    const double gainOfUnderdog = computeEloRatings({1, 2, 3}, underdogWins, config).at(2) - 1500.0;

    EXPECT_GT(gainOfFavourite, 0.0);
    EXPECT_GT(gainOfUnderdog, gainOfFavourite);  // the surprise is worth more
}

TEST(EloRatings, RatingPointsAreNeitherCreatedNorDestroyed) {
    const std::vector<MatchResult> season = {result(1, 2, 3, 1), result(3, 4, 0, 0),
                                             result(2, 3, 2, 2), result(4, 1, 1, 0),
                                             result(1, 3, 0, 2), result(2, 4, 5, 1)};

    const auto ratings = computeEloRatings({1, 2, 3, 4}, season);

    double total = 0.0;
    for (const auto& [team, rating] : ratings) {
        total += rating;
    }
    EXPECT_NEAR(total, 4 * 1500.0, 1e-9);  // zero-sum: only moved between teams
}

TEST(EloRatings, OrderOfResultsMatters) {
    const auto aFirst = computeEloRatings({1, 2}, {result(1, 2, 1, 0), result(2, 1, 1, 0)});
    const auto bFirst = computeEloRatings({1, 2}, {result(2, 1, 1, 0), result(1, 2, 1, 0)});

    // Same two results, different order -> different ratings (the later result
    // is judged against ratings that already include the earlier one)
    EXPECT_GT(std::abs(aFirst.at(1) - bFirst.at(1)), 1.0);
}

TEST(EloRatings, HomeAdvantageMakesAHomeDrawCostTheHomeTeam) {
    const EloConfig config{.initialRating = 1500.0, .kFactor = 20.0, .homeAdvantage = 100.0};

    const auto ratings = computeEloRatings({1, 2}, {result(1, 2, 1, 1)}, config);

    // At home, team 1 was expected to do better than a draw
    EXPECT_LT(ratings.at(1), 1500.0);
    EXPECT_GT(ratings.at(2), 1500.0);
}

// ---------------------------------------------------------------- invalid input

TEST(EloRatings, ThrowsOnUnknownTeam) {
    EXPECT_THROW((void)computeEloRatings({1, 2}, {result(1, 9, 1, 0)}), std::invalid_argument);
}

TEST(EloRatings, ThrowsOnNonPositiveKFactor) {
    const EloConfig config{.initialRating = 1500.0, .kFactor = 0.0};
    EXPECT_THROW((void)computeEloRatings({1, 2}, {}, config), std::invalid_argument);
}
