#pragma once

#include <drogon/utils/coroutine.h>
#include <trantor/net/EventLoop.h>

#include <cstdint>
#include <memory>
#include <optional>

#include "repository/SeasonRepository.hpp"
#include "repository/SimulationRepository.hpp"

namespace matchday::service {

// Largest seed: 2^53 - 1 (JavaScript's Number.MAX_SAFE_INTEGER). JSON numbers above it
// are silently rounded by JavaScript clients, and a rounded seed no longer reproduces
// the run. Found in the browser (Phase 9): a random seed came back as 5998818858655920000.
inline constexpr std::int64_t kMaxSeed = (std::int64_t{1} << 53) - 1;

struct SimulationRequest {
    int iterations = 100'000;
    std::optional<std::int64_t> seed;  // none -> a random seed is chosen (and stored)
};

// G4: Monte Carlo forecast of the rest of a season.
class SimulationService {
public:
    // `workerLoop`: a separate thread for CPU-heavy work. The simulation must NEVER run
    // on a Drogon I/O thread: while it computes, that thread could not serve any request.
    SimulationService(std::shared_ptr<repository::SeasonRepository> seasons,
                      std::shared_ptr<repository::SimulationRepository> simulations,
                      trantor::EventLoop* workerLoop);

    // Loads the season, simulates it off the I/O thread, stores the run, returns it.
    // Throws NotFoundError, UnprocessableError (< 2 teams, no fixtures generated yet).
    [[nodiscard]] drogon::Task<repository::SimulationRunView> runSimulation(
        std::int64_t seasonId, SimulationRequest request) const;

    // Throws NotFoundError (season unknown, or no simulation run yet)
    [[nodiscard]] drogon::Task<repository::SimulationRunView> latest(std::int64_t seasonId) const;

private:
    std::shared_ptr<repository::SeasonRepository> seasons_;
    std::shared_ptr<repository::SimulationRepository> simulations_;
    trantor::EventLoop* workerLoop_;
};

}  // namespace matchday::service
