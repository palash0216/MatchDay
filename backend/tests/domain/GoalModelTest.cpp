#include <gtest/gtest.h>

#include <cmath>
#include <stdexcept>

#include "domain/GoalModel.hpp"

using matchday::domain::expectedGoals;
using matchday::domain::ExpectedGoals;
using matchday::domain::GoalModelConfig;
using matchday::domain::outcomeProbabilities;
using matchday::domain::poissonProbability;

// ---------------------------------------------------------------- Poisson distribution

TEST(Poisson, ZeroGoalsIsEToTheMinusLambda) {
    EXPECT_NEAR(poissonProbability(0, 1.5), std::exp(-1.5), 1e-12);  // about 0.223
}

TEST(Poisson, MatchesTheFormulaForSmallValues) {
    // lambda^k * e^-lambda / k!
    EXPECT_NEAR(poissonProbability(1, 1.5), 1.5 * std::exp(-1.5), 1e-12);
    EXPECT_NEAR(poissonProbability(3, 2.0), 8.0 * std::exp(-2.0) / 6.0, 1e-12);
}

TEST(Poisson, AllProbabilitiesAddUpToOne) {
    double total = 0.0;
    for (int goals = 0; goals <= 40; ++goals) {
        total += poissonProbability(goals, 2.7);
    }
    EXPECT_NEAR(total, 1.0, 1e-12);
}

TEST(Poisson, LargeGoalCountsDoNotOverflow) {
    // 170! is about 7e306, 171! is infinite as a double; the step-by-step method never needs it
    const double p = poissonProbability(200, 150.0);
    EXPECT_TRUE(std::isfinite(p));
    EXPECT_GT(p, 0.0);
}

TEST(Poisson, LambdaZeroMeansNoGoals) {
    EXPECT_DOUBLE_EQ(poissonProbability(0, 0.0), 1.0);
    EXPECT_DOUBLE_EQ(poissonProbability(2, 0.0), 0.0);
}

TEST(Poisson, NegativeGoalsHaveProbabilityZero) {
    EXPECT_DOUBLE_EQ(poissonProbability(-1, 1.5), 0.0);
}

TEST(Poisson, ThrowsOnNegativeLambda) {
    EXPECT_THROW((void)poissonProbability(1, -0.5), std::invalid_argument);
}

// ---------------------------------------------------------------- expected goals from Elo

namespace {
const GoalModelConfig kNoHomeAdvantage{
    .averageGoalsPerTeam = 1.4, .homeAdvantage = 0.0, .strengthSensitivity = 1.0};
}

TEST(ExpectedGoals, EqualTeamsWithoutHomeAdvantageBothGetTheAverage) {
    const auto goals = expectedGoals(1500.0, 1500.0, kNoHomeAdvantage);

    EXPECT_DOUBLE_EQ(goals.home, 1.4);
    EXPECT_DOUBLE_EQ(goals.away, 1.4);
}

TEST(ExpectedGoals, StrongerTeamIsExpectedToScoreMore) {
    const auto goals = expectedGoals(1700.0, 1500.0, kNoHomeAdvantage);

    EXPECT_GT(goals.home, 1.4);
    EXPECT_LT(goals.away, 1.4);
}

TEST(ExpectedGoals, SwappingTheRatingsSwapsTheExpectations) {
    const auto a = expectedGoals(1650.0, 1480.0, kNoHomeAdvantage);
    const auto b = expectedGoals(1480.0, 1650.0, kNoHomeAdvantage);

    EXPECT_NEAR(a.home, b.away, 1e-12);
    EXPECT_NEAR(a.away, b.home, 1e-12);
}

TEST(ExpectedGoals, ProductStaysConstantSoTotalGoalLevelIsStable) {
    // home * away = average^2 for every rating gap (one side gains what the other loses)
    const auto goals = expectedGoals(1820.0, 1390.0, kNoHomeAdvantage);
    EXPECT_NEAR(goals.home * goals.away, 1.4 * 1.4, 1e-12);
}

TEST(ExpectedGoals, HomeAdvantageHelpsTheHomeTeam) {
    const auto goals = expectedGoals(1500.0, 1500.0);  // default config: 60 points

    EXPECT_GT(goals.home, goals.away);
}

// ---------------------------------------------------------------- win / draw / loss

TEST(OutcomeProbabilities, AddUpToOne) {
    const auto p = outcomeProbabilities({.home = 1.8, .away = 1.1});
    EXPECT_NEAR(p.homeWin + p.draw + p.awayWin, 1.0, 1e-9);
}

TEST(OutcomeProbabilities, EqualExpectationsAreSymmetric) {
    const auto p = outcomeProbabilities({.home = 1.3, .away = 1.3});
    EXPECT_NEAR(p.homeWin, p.awayWin, 1e-12);
}

TEST(OutcomeProbabilities, KnownDrawProbabilityForLambdaOneEach) {
    // P(draw) = sum over k of (e^-1 / k!)^2 = e^-2 * I0(2) = 0.30850...
    const auto p = outcomeProbabilities({.home = 1.0, .away = 1.0});
    EXPECT_NEAR(p.draw, 0.308508, 1e-6);
}

TEST(OutcomeProbabilities, StrongerHomeTeamWinsMoreOften) {
    const auto p = outcomeProbabilities(expectedGoals(1700.0, 1500.0));

    EXPECT_GT(p.homeWin, p.awayWin);
    EXPECT_GT(p.homeWin, 0.5);
}

TEST(OutcomeProbabilities, AverageTeamsLookLikeRealFootball) {
    // Equal teams with home advantage: roughly 45% home, 25% draw, 30% away,
    // which is close to long-term league statistics.
    const auto p = outcomeProbabilities(expectedGoals(1500.0, 1500.0));

    EXPECT_NEAR(p.homeWin, 0.45, 0.05);
    EXPECT_NEAR(p.draw, 0.25, 0.05);
    EXPECT_NEAR(p.awayWin, 0.30, 0.05);
}
