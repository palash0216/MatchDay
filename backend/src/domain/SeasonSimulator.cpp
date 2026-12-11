#include "domain/SeasonSimulator.hpp"

#include <algorithm>
#include <cstddef>
#include <stdexcept>
#include <unordered_map>
#include <utility>

#include "domain/LeagueTable.hpp"
#include "domain/Random.hpp"

namespace matchday::domain {

namespace {

// Everything one remaining fixture needs during the hot loop, computed ONCE up front.
struct PreparedFixture {
    std::int64_t homeTeamId = 0;
    std::int64_t awayTeamId = 0;
    ExpectedGoals goals;
};

// Per-team counters while the simulation runs
struct Tally {
    std::vector<std::int64_t> positionCounts;  // [p] = how often the team finished at p + 1
    double pointsSum = 0.0;
    double positionSum = 0.0;
};

}  // namespace

SimulationResult simulateSeason(const SimulationInput& input, int iterations, std::uint64_t seed) {
    if (iterations < 1) {
        throw std::invalid_argument("iterations must be at least 1");
    }
    const auto teamCount = input.teamIds.size();
    if (input.relegationSpots < 0 || static_cast<std::size_t>(input.relegationSpots) > teamCount) {
        throw std::invalid_argument("relegationSpots must be between 0 and the number of teams");
    }

    // 1. Ratings from the season so far (throws on unknown teams)
    const auto ratings = computeEloRatings(input.teamIds, input.playedResults, input.elo);

    // 2. Expected goals for every remaining fixture, once
    std::vector<PreparedFixture> fixtures;
    fixtures.reserve(input.remaining.size());
    for (const auto& fixture : input.remaining) {
        if (!ratings.contains(fixture.homeTeamId) || !ratings.contains(fixture.awayTeamId)) {
            throw std::invalid_argument("Remaining fixture contains an unknown team");
        }
        fixtures.push_back({.homeTeamId = fixture.homeTeamId,
                            .awayTeamId = fixture.awayTeamId,
                            .goals = expectedGoals(ratings.at(fixture.homeTeamId),
                                                   ratings.at(fixture.awayTeamId), input.goals)});
    }

    std::unordered_map<std::int64_t, Tally> tallies;
    for (const auto teamId : input.teamIds) {
        tallies[teamId].positionCounts.assign(teamCount, 0);
    }

    // 3. The Monte Carlo loop
    Random random(seed);
    std::vector<MatchResult> season = input.playedResults;  // played + simulated
    const auto playedCount = season.size();
    season.resize(playedCount + fixtures.size());

    for (int iteration = 0; iteration < iterations; ++iteration) {
        for (std::size_t i = 0; i < fixtures.size(); ++i) {
            const auto& fixture = fixtures[i];
            season[playedCount + i] = {.homeTeamId = fixture.homeTeamId,
                                       .awayTeamId = fixture.awayTeamId,
                                       .homeGoals = random.poisson(fixture.goals.home),
                                       .awayGoals = random.poisson(fixture.goals.away)};
        }

        const auto table = computeStandings(input.teamIds, season);
        for (const auto& row : table) {
            auto& tally = tallies.at(row.teamId);
            ++tally.positionCounts[static_cast<std::size_t>(row.position - 1)];
            tally.pointsSum += row.points();
            tally.positionSum += row.position;
        }
    }

    // 4. Counts -> probabilities
    const auto n = static_cast<double>(iterations);
    const auto firstRelegated = teamCount - static_cast<std::size_t>(input.relegationSpots);

    SimulationResult result{.iterations = iterations, .seed = seed, .teams = {}};
    result.teams.reserve(teamCount);
    for (const auto teamId : input.teamIds) {
        const auto& tally = tallies.at(teamId);
        TeamOutcome outcome{.teamId = teamId,
                            .pTitle = 0.0,
                            .pRelegation = 0.0,
                            .expectedPoints = tally.pointsSum / n,
                            .averagePosition = tally.positionSum / n,
                            .positionProbabilities = {}};
        outcome.positionProbabilities.reserve(teamCount);
        for (std::size_t p = 0; p < teamCount; ++p) {
            const double probability = static_cast<double>(tally.positionCounts[p]) / n;
            outcome.positionProbabilities.push_back(probability);
            if (p >= firstRelegated) {
                outcome.pRelegation += probability;
            }
        }
        outcome.pTitle =
            outcome.positionProbabilities.empty() ? 0.0 : outcome.positionProbabilities.front();
        result.teams.push_back(std::move(outcome));
    }

    std::ranges::sort(result.teams, [](const TeamOutcome& a, const TeamOutcome& b) {
        if (a.averagePosition != b.averagePosition) {
            return a.averagePosition < b.averagePosition;
        }
        return a.teamId < b.teamId;
    });
    return result;
}

}  // namespace matchday::domain
