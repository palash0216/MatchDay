#include "domain/SeasonSimulator.hpp"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <exception>
#include <mutex>
#include <span>
#include <stdexcept>
#include <thread>
#include <utility>

#include "domain/LeagueTable.hpp"
#include "domain/Random.hpp"

namespace matchday::domain {

namespace {

// Everything one remaining fixture needs in the hot loop, computed ONCE up front.
struct PreparedFixture {
    std::uint32_t home = 0;  // team index, not id
    std::uint32_t away = 0;
    PoissonSampler homeGoals;
    PoissonSampler awayGoals;
};

// Counters of one worker, indexed by team index. Integers only, so adding the
// workers' counters together gives the same total in any order.
struct Tally {
    explicit Tally(std::size_t teams)
        : teamCount(teams),
          positionCounts(teams * teams, 0),
          pointsSum(teams, 0),
          positionSum(teams, 0) {}

    void add(const Tally& other) {
        for (std::size_t i = 0; i < positionCounts.size(); ++i) {
            positionCounts[i] += other.positionCounts[i];
        }
        for (std::size_t t = 0; t < teamCount; ++t) {
            pointsSum[t] += other.pointsSum[t];
            positionSum[t] += other.positionSum[t];
        }
    }

    std::size_t teamCount;
    std::vector<std::int64_t> positionCounts;  // [team * teamCount + position - 1]
    std::vector<std::int64_t> pointsSum;
    std::vector<std::int64_t> positionSum;
};

// Read-only data shared by all workers (spans: views into the caller's vectors)
struct SharedData {
    std::span<const std::int64_t> teamIds;
    std::span<const IndexedResult> played;
    std::span<const PreparedFixture> fixtures;
    int iterations = 0;
    std::uint64_t seed = 0;
};

// One worker: takes chunk after chunk until none are left.
// Owns its calculator, season buffer and counters -> no locking in the hot loop.
void runWorker(const SharedData& shared, std::atomic<int>& nextChunk, Tally& tally) {
    LeagueTableCalculator calculator({shared.teamIds.begin(), shared.teamIds.end()});
    std::vector<IndexedResult> season(shared.played.begin(), shared.played.end());
    const auto playedCount = season.size();
    season.resize(playedCount + shared.fixtures.size());
    const auto teamCount = shared.teamIds.size();

    const int chunkCount = (shared.iterations + kSimulationChunkSize - 1) / kSimulationChunkSize;
    for (int chunk = nextChunk.fetch_add(1); chunk < chunkCount; chunk = nextChunk.fetch_add(1)) {
        Random random(deriveSeed(shared.seed, static_cast<std::uint64_t>(chunk)));
        const int begin = chunk * kSimulationChunkSize;
        const int end = std::min(begin + kSimulationChunkSize, shared.iterations);

        for (int iteration = begin; iteration < end; ++iteration) {
            for (std::size_t i = 0; i < shared.fixtures.size(); ++i) {
                const auto& fixture = shared.fixtures[i];
                // Order of the two draws matters for reproducibility: home first
                const int homeGoals = fixture.homeGoals.sample(random);
                const int awayGoals = fixture.awayGoals.sample(random);
                season[playedCount + i] = {.home = fixture.home,
                                           .away = fixture.away,
                                           .homeGoals = homeGoals,
                                           .awayGoals = awayGoals};
            }

            for (const auto& row : calculator.compute(season)) {
                const auto team = calculator.indexOf(row.teamId);
                const auto position = static_cast<std::size_t>(row.position);
                ++tally.positionCounts[team * teamCount + position - 1];
                tally.pointsSum[team] += row.points();
                tally.positionSum[team] += row.position;
            }
        }
    }
}

}  // namespace

// seed/threads are both integers: a mix-up would still give correct probabilities
// (just another stream / thread count); the public header documents the order.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
SimulationResult simulateSeason(const SimulationInput& input, int iterations, std::uint64_t seed,
                                unsigned threads) {
    if (iterations < 1) {
        throw std::invalid_argument("iterations must be at least 1");
    }
    const auto teamCount = input.teamIds.size();
    if (input.relegationSpots < 0 || static_cast<std::size_t>(input.relegationSpots) > teamCount) {
        throw std::invalid_argument("relegationSpots must be between 0 and the number of teams");
    }

    // 1. Ratings from the season so far (throws on unknown teams)
    const auto ratings = computeEloRatings(input.teamIds, input.playedResults, input.elo);

    // 2. Validate + index everything ONCE (all throwing happens here, before any thread)
    const LeagueTableCalculator indexer(input.teamIds);
    std::vector<IndexedResult> played;
    played.reserve(input.playedResults.size());
    for (const auto& result : input.playedResults) {
        played.push_back(indexer.toIndexed(result));
    }

    std::vector<PreparedFixture> fixtures;
    fixtures.reserve(input.remaining.size());
    for (const auto& fixture : input.remaining) {
        if (!ratings.contains(fixture.homeTeamId) || !ratings.contains(fixture.awayTeamId) ||
            fixture.homeTeamId == fixture.awayTeamId) {
            throw std::invalid_argument("Remaining fixture contains an unknown team");
        }
        const auto goals = expectedGoals(ratings.at(fixture.homeTeamId),
                                         ratings.at(fixture.awayTeamId), input.goals);
        fixtures.push_back({.home = indexer.indexOf(fixture.homeTeamId),
                            .away = indexer.indexOf(fixture.awayTeamId),
                            .homeGoals = PoissonSampler(goals.home),
                            .awayGoals = PoissonSampler(goals.away)});
    }

    // 3. The Monte Carlo loop, split over worker threads
    const int chunkCount = (iterations + kSimulationChunkSize - 1) / kSimulationChunkSize;
    unsigned workerCount = threads == 0 ? std::thread::hardware_concurrency() : threads;
    workerCount = std::clamp(workerCount, 1U, static_cast<unsigned>(chunkCount));

    const SharedData shared{.teamIds = input.teamIds,
                            .played = played,
                            .fixtures = fixtures,
                            .iterations = iterations,
                            .seed = seed};
    std::atomic<int> nextChunk{0};
    std::vector<Tally> tallies(workerCount, Tally(teamCount));
    std::exception_ptr failure;
    std::mutex failureMutex;
    {
        std::vector<std::jthread> workers;
        workers.reserve(workerCount);
        for (unsigned w = 0; w < workerCount; ++w) {
            workers.emplace_back([&, w] {
                try {
                    runWorker(shared, nextChunk, tallies[w]);
                } catch (...) {
                    const std::scoped_lock lock(failureMutex);
                    failure = std::current_exception();
                }
            });
        }
    }  // jthread joins automatically here
    if (failure) {
        std::rethrow_exception(failure);
    }

    Tally total(teamCount);
    for (const auto& tally : tallies) {
        total.add(tally);
    }

    // 4. Counts -> probabilities
    const auto n = static_cast<double>(iterations);
    const auto firstRelegated = teamCount - static_cast<std::size_t>(input.relegationSpots);

    SimulationResult result{.iterations = iterations, .seed = seed, .teams = {}};
    result.teams.reserve(teamCount);
    for (std::size_t t = 0; t < teamCount; ++t) {
        TeamOutcome outcome{.teamId = input.teamIds[t],
                            .pTitle = 0.0,
                            .pRelegation = 0.0,
                            .expectedPoints = static_cast<double>(total.pointsSum[t]) / n,
                            .averagePosition = static_cast<double>(total.positionSum[t]) / n,
                            .positionProbabilities = {}};
        outcome.positionProbabilities.reserve(teamCount);
        for (std::size_t p = 0; p < teamCount; ++p) {
            const double probability =
                static_cast<double>(total.positionCounts[t * teamCount + p]) / n;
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
