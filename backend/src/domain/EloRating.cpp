#include "domain/EloRating.hpp"

#include <cmath>
#include <stdexcept>

namespace matchday::domain {

double expectedScore(double ratingA, double ratingB) {
    return 1.0 / (1.0 + std::pow(10.0, (ratingB - ratingA) / 400.0));
}

std::unordered_map<std::int64_t, double> computeEloRatings(
    const std::vector<std::int64_t>& teamIds, const std::vector<MatchResult>& resultsInOrder,
    const EloConfig& config) {
    if (config.kFactor <= 0.0) {
        throw std::invalid_argument("kFactor must be positive");
    }

    std::unordered_map<std::int64_t, double> ratings;
    for (const auto teamId : teamIds) {
        ratings[teamId] = config.initialRating;
    }

    for (const auto& result : resultsInOrder) {
        if (!ratings.contains(result.homeTeamId) || !ratings.contains(result.awayTeamId)) {
            throw std::invalid_argument("Result contains an unknown team");
        }
        double& home = ratings.at(result.homeTeamId);
        double& away = ratings.at(result.awayTeamId);

        // What actually happened, from the home team's view: 1 win, 0.5 draw, 0 loss
        double actual = 0.5;
        if (result.homeGoals > result.awayGoals) {
            actual = 1.0;
        } else if (result.homeGoals < result.awayGoals) {
            actual = 0.0;
        }

        // What the ratings predicted (home team gets its home advantage)
        const double expected = expectedScore(home + config.homeAdvantage, away);

        // Surprise = actual - expected. Big surprise -> big change.
        const double change = config.kFactor * (actual - expected);
        home += change;
        away -= change;
    }
    return ratings;
}

}  // namespace matchday::domain
