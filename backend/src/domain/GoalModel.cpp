#include "domain/GoalModel.hpp"

#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <vector>

namespace matchday::domain {

namespace {

// P(0), P(1), ..., P(maxGoals) for one lambda.
// Built step by step: P(k) = P(k-1) * lambda / k. This never computes k! or lambda^k
// directly, so nothing overflows (20! already exceeds what a 64-bit integer can hold).
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): a rate and a count, covered by tests
std::vector<double> poissonTable(double lambda, int maxGoals) {
    std::vector<double> table(static_cast<std::size_t>(maxGoals) + 1);
    table[0] = std::exp(-lambda);
    for (int k = 1; k <= maxGoals; ++k) {
        const auto index = static_cast<std::size_t>(k);
        table[index] = table[index - 1] * lambda / k;
    }
    return table;
}

}  // namespace

double poissonProbability(int goals, double lambda) {
    if (lambda < 0.0) {
        throw std::invalid_argument("lambda must not be negative");
    }
    if (goals < 0) {
        return 0.0;
    }
    return poissonTable(lambda, goals).back();
}

ExpectedGoals expectedGoals(double homeRating, double awayRating, const GoalModelConfig& config) {
    const double strength = (homeRating + config.homeAdvantage - awayRating) / 400.0;
    const double factor = std::exp(config.strengthSensitivity * strength);
    return {.home = config.averageGoalsPerTeam * factor,
            .away = config.averageGoalsPerTeam / factor};
}

OutcomeProbabilities outcomeProbabilities(const ExpectedGoals& goals, int maxGoals) {
    if (maxGoals < 0) {
        throw std::invalid_argument("maxGoals must not be negative");
    }
    const auto home = poissonTable(goals.home, maxGoals);
    const auto away = poissonTable(goals.away, maxGoals);

    // Independent events: P(home = h AND away = a) = P(home = h) * P(away = a)
    OutcomeProbabilities result;
    for (std::size_t h = 0; h < home.size(); ++h) {
        for (std::size_t a = 0; a < away.size(); ++a) {
            const double p = home[h] * away[a];
            if (h > a) {
                result.homeWin += p;
            } else if (h == a) {
                result.draw += p;
            } else {
                result.awayWin += p;
            }
        }
    }
    return result;
}

}  // namespace matchday::domain
