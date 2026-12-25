#include "service/SimulationService.hpp"

#include <chrono>
#include <limits>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "domain/SeasonSimulator.hpp"
#include "service/ServiceErrors.hpp"

namespace matchday::service {

namespace {

// 63 random bits: fits a non-negative BIGINT
std::int64_t randomSeed() {
    std::random_device device;
    const auto high = static_cast<std::uint64_t>(device());
    const auto low = static_cast<std::uint64_t>(device());
    // 53 random bits: every seed fits exactly into a JSON number in any client
    return static_cast<std::int64_t>(((high << 32U) | low) & static_cast<std::uint64_t>(kMaxSeed));
}

std::string seasonNotFound(std::int64_t seasonId) {
    return "Season " + std::to_string(seasonId) + " does not exist.";
}

}  // namespace

SimulationService::SimulationService(std::shared_ptr<repository::SeasonRepository> seasons,
                                     std::shared_ptr<repository::SimulationRepository> simulations,
                                     trantor::EventLoop* workerLoop)
    : seasons_(std::move(seasons)), simulations_(std::move(simulations)), workerLoop_(workerLoop) {}

drogon::Task<repository::SimulationRunView> SimulationService::runSimulation(
    std::int64_t seasonId, SimulationRequest request) const {
    // 1. Load everything the domain needs (I/O thread, non-blocking DB calls)
    const auto relegationSpots = co_await seasons_->findRelegationSpots(seasonId);
    if (!relegationSpots) {
        throw NotFoundError(seasonNotFound(seasonId));
    }
    const auto teams = co_await seasons_->findTeams(seasonId);
    if (teams.size() < 2) {
        throw UnprocessableError("A season needs at least two registered teams.");
    }
    if (*relegationSpots > static_cast<int>(teams.size())) {
        throw UnprocessableError("The season has more relegation spots than teams.");
    }

    domain::SimulationInput input;
    input.relegationSpots = *relegationSpots;
    input.teamIds.reserve(teams.size());
    for (const auto& team : teams) {
        input.teamIds.push_back(team.id);
    }
    input.playedResults = co_await seasons_->findFinishedResults(seasonId);
    input.remaining = co_await seasons_->findScheduledFixtures(seasonId);
    if (input.playedResults.empty() && input.remaining.empty()) {
        throw UnprocessableError("Season " + std::to_string(seasonId) +
                                 " has no matches yet. Generate the fixtures first.");
    }

    const std::int64_t seed = request.seed.value_or(randomSeed());

    // 2. Simulate on the worker thread; the coroutine continues on THIS thread afterwards.
    //    The lambda may capture by reference: this coroutine frame stays alive while it waits.
    auto* const ioLoop = trantor::EventLoop::getEventLoopOfCurrentThread();
    domain::SimulationResult result;
    const auto started = std::chrono::steady_clock::now();
    co_await drogon::queueInLoopCoro(
        workerLoop_,
        [&] {
            result =
                domain::simulateSeason(input, request.iterations, static_cast<std::uint64_t>(seed));
        },
        ioLoop);
    const auto durationMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                std::chrono::steady_clock::now() - started)
                                .count();

    // 3. Store (one transaction) and return the stored run, exactly as GET will show it
    const auto runId = co_await simulations_->insertRun({.seasonId = seasonId,
                                                         .durationMs = static_cast<int>(durationMs),
                                                         .result = std::move(result)});
    auto stored = co_await simulations_->findRun(runId);
    if (!stored) {
        throw std::logic_error("Simulation run vanished right after insert");
    }
    co_return std::move(*stored);
}

drogon::Task<repository::SimulationRunView> SimulationService::latest(std::int64_t seasonId) const {
    if (!co_await seasons_->exists(seasonId)) {
        throw NotFoundError(seasonNotFound(seasonId));
    }
    auto run = co_await simulations_->findLatest(seasonId);
    if (!run) {
        throw NotFoundError("Season " + std::to_string(seasonId) + " has not been simulated yet.");
    }
    co_return std::move(*run);
}

}  // namespace matchday::service
