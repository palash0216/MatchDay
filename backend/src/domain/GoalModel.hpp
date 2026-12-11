#pragma once

namespace matchday::domain {

// How Elo ratings are turned into expected goals.
struct GoalModelConfig {
    double averageGoalsPerTeam = 1.4;  // goals per team per match in an average game
    double homeAdvantage = 60.0;       // Elo points the home team gets for the prediction
    double strengthSensitivity = 1.0;  // how strongly a rating gap changes the goal rates
};

// Expected goals (the Poisson parameter lambda) for each side of one match.
struct ExpectedGoals {
    double home = 0.0;
    double away = 0.0;
};

struct OutcomeProbabilities {
    double homeWin = 0.0;
    double draw = 0.0;
    double awayWin = 0.0;
};

// P(X = goals) for a Poisson distribution with mean lambda:
//   lambda^goals * e^-lambda / goals!
// Returns 0 for negative goals. Throws std::invalid_argument for lambda < 0.
[[nodiscard]] double poissonProbability(int goals, double lambda);

// strength = (homeRating + homeAdvantage - awayRating) / 400
// home = average * e^( sensitivity * strength)
// away = average * e^(-sensitivity * strength)
// Equal teams without home advantage -> both get the average.
[[nodiscard]] ExpectedGoals expectedGoals(double homeRating, double awayRating,
                                          const GoalModelConfig& config = {});

// Win/draw/loss probabilities, assuming home and away goals are independent Poisson
// variables. Scores up to maxGoals per team are considered (the rest is negligible).
[[nodiscard]] OutcomeProbabilities outcomeProbabilities(const ExpectedGoals& goals,
                                                        int maxGoals = 15);

}  // namespace matchday::domain
