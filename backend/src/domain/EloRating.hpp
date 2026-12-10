#pragma once

#include <cstdint>
#include <unordered_map>
#include <vector>

#include "domain/MatchResult.hpp"

namespace matchday::domain {

struct EloConfig {
    double initialRating = 1500.0;  // every team starts here
    double kFactor = 20.0;          // how strongly one result moves the ratings
    double homeAdvantage = 0.0;     // rating points added to the home team for the expectation
};

// Probability-like expected score of A against B (win = 1, draw = 0.5, loss = 0):
//   E = 1 / (1 + 10^((ratingB - ratingA) / 400))
// Equal ratings -> 0.5. 400 points stronger -> about 0.909.
[[nodiscard]] double expectedScore(double ratingA, double ratingB);

// Applies all results IN THE GIVEN ORDER (chronological!) and returns each team's rating.
// After each match:  change = K * (actual - expected)
//   home rating += change,  away rating -= change   (zero-sum: rating moves from one to the other)
//
// Throws std::invalid_argument for an unknown team or a kFactor <= 0.
[[nodiscard]] std::unordered_map<std::int64_t, double> computeEloRatings(
    const std::vector<std::int64_t>& teamIds, const std::vector<MatchResult>& resultsInOrder,
    const EloConfig& config = {});

}  // namespace matchday::domain
