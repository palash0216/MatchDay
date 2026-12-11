// Benchmarks for the hot paths of the season simulator.
// Scenario everywhere: 16 teams, double round robin (240 matches), half of it played.
#include <benchmark/benchmark.h>

#include <cstdint>
#include <vector>

#include "domain/FixtureGenerator.hpp"
#include "domain/LeagueTable.hpp"
#include "domain/Random.hpp"
#include "domain/SeasonSimulator.hpp"

namespace {

using namespace matchday::domain;  // NOLINT(google-build-using-namespace): benchmark file

std::vector<std::int64_t> teams16() {
    std::vector<std::int64_t> ids;
    for (std::int64_t id = 1; id <= 16; ++id) {
        ids.push_back(id);
    }
    return ids;
}

std::vector<MatchResult> fullSeason(const std::vector<std::int64_t>& ids) {
    Random random(7);
    std::vector<MatchResult> results;
    for (const auto& fixture : generateDoubleRoundRobin(ids)) {
        results.push_back(
            {fixture.homeTeamId, fixture.awayTeamId, random.poisson(1.5), random.poisson(1.1)});
    }
    return results;
}

SimulationInput halfPlayedSeason() {
    const auto ids = teams16();
    const auto all = fullSeason(ids);
    SimulationInput input;
    input.teamIds = ids;
    const auto half = all.size() / 2;
    input.playedResults.assign(all.begin(), all.begin() + static_cast<std::ptrdiff_t>(half));
    for (auto it = all.begin() + static_cast<std::ptrdiff_t>(half); it != all.end(); ++it) {
        input.remaining.push_back({.homeTeamId = it->homeTeamId, .awayTeamId = it->awayTeamId});
    }
    return input;
}

// The old way: build everything (hash map, vectors) on every call
void BM_ComputeStandings(benchmark::State& state) {
    const auto ids = teams16();
    const auto results = fullSeason(ids);
    for (auto _ : state) {
        benchmark::DoNotOptimize(computeStandings(ids, results));
    }
}
BENCHMARK(BM_ComputeStandings);

// The new way: calculator built once, indexed results, buffers reused
void BM_LeagueTableCalculator(benchmark::State& state) {
    const auto ids = teams16();
    const auto results = fullSeason(ids);
    LeagueTableCalculator calculator(ids);
    std::vector<IndexedResult> indexed;
    indexed.reserve(results.size());
    for (const auto& result : results) {
        indexed.push_back(calculator.toIndexed(result));
    }
    for (auto _ : state) {
        benchmark::DoNotOptimize(calculator.compute(indexed).data());
    }
}
BENCHMARK(BM_LeagueTableCalculator);

void BM_RandomPoisson(benchmark::State& state) {
    Random random(1);
    for (auto _ : state) {
        benchmark::DoNotOptimize(random.poisson(1.4));
    }
}
BENCHMARK(BM_RandomPoisson);

void BM_PoissonSampler(benchmark::State& state) {
    Random random(1);
    const PoissonSampler sampler(1.4);
    for (auto _ : state) {
        benchmark::DoNotOptimize(sampler.sample(random));
    }
}
BENCHMARK(BM_PoissonSampler);

// Whole simulation; argument = number of threads (0 = all cores)
void BM_SimulateSeason100k(benchmark::State& state) {
    const auto input = halfPlayedSeason();
    const auto threads = static_cast<unsigned>(state.range(0));
    for (auto _ : state) {
        benchmark::DoNotOptimize(simulateSeason(input, 100'000, 42, threads));
    }
}
BENCHMARK(BM_SimulateSeason100k)
    ->Arg(1)
    ->Arg(2)
    ->Arg(4)
    ->Unit(benchmark::kMillisecond)
    ->UseRealTime();  // wall-clock time: CPU time of the main thread would hide the workers

}  // namespace
