#pragma once

#include <cstdint>
#include <vector>

#include "domain/EloRating.hpp"
#include "domain/GoalModel.hpp"
#include "domain/MatchResult.hpp"

namespace matchday::domain {

// A match that hasn't been played yet.
struct RemainingFixture {
    std::int64_t homeTeamId = 0;
    std::int64_t awayTeamId = 0;
};

struct SimulationInput {
    std::vector<std::int64_t> teamIds;
    std::vector<MatchResult> playedResults;   // finished matches, in the order they were played
    std::vector<RemainingFixture> remaining;  // matches still to come
    int relegationSpots = 2;                  // the bottom N positions are relegated
    EloConfig elo{};                          // how ratings are computed from playedResults
    GoalModelConfig goals{};                  // how ratings become expected goals
};

// What the simulation says about one team.
struct TeamOutcome {
    std::int64_t teamId = 0;
    double pTitle = 0.0;                        // probability of finishing 1st
    double pRelegation = 0.0;                   // probability of finishing in the bottom N
    double expectedPoints = 0.0;                // average final points
    double averagePosition = 0.0;               // average final position (1 = top)
    std::vector<double> positionProbabilities;  // [0] = P(1st), [1] = P(2nd), ...
};

struct SimulationResult {
    int iterations = 0;
    std::uint64_t seed = 0;
    std::vector<TeamOutcome> teams;  // sorted by averagePosition (likely final table)
};

// Monte Carlo simulation of the rest of the season:
//   1. Elo ratings from the played results (kept fixed during the simulation)
//   2. expected goals for every remaining fixture (Poisson model)
//   3. `iterations` times: roll every remaining score, compute the final table
//      with computeStandings (all tie-breakers included), record each position
//   4. turn the counts into probabilities
//
// Parallel and reproducible: the iterations are split into fixed chunks of
// kSimulationChunkSize; chunk c always uses the random stream deriveSeed(seed, c), and
// worker threads just pick up the next free chunk. All counters are integers, so the
// merge order does not matter: same input + same seed -> exactly the same result,
// with 1 thread or 16.
//
// `threads`: number of worker threads, 0 = std::thread::hardware_concurrency().
// Throws std::invalid_argument for iterations < 1 or an invalid relegationSpots.
inline constexpr int kSimulationChunkSize = 1000;

[[nodiscard]] SimulationResult simulateSeason(const SimulationInput& input, int iterations,
                                              std::uint64_t seed, unsigned threads = 0);

}  // namespace matchday::domain
