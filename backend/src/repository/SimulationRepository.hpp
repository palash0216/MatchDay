#pragma once

#include <drogon/orm/DbClient.h>
#include <drogon/utils/coroutine.h>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "domain/SeasonSimulator.hpp"
#include "repository/SeasonRepository.hpp"

namespace matchday::repository {

// One stored team line of a run (read model for the API)
struct SimulationTeamView {
    TeamRef team;
    double pTitle = 0.0;
    double pRelegation = 0.0;
    double expectedPoints = 0.0;
    double averagePosition = 0.0;
    std::vector<double> positionProbabilities;
};

struct SimulationRunView {
    std::int64_t id = 0;
    std::int64_t seasonId = 0;
    int iterations = 0;
    std::int64_t seed = 0;
    std::string createdAt;  // ISO 8601 in UTC
    int durationMs = 0;
    std::vector<SimulationTeamView> results;  // sorted by averagePosition, then team id
};

// What the service hands over for storing (plain data, no HTTP, no JSON)
struct NewSimulationRun {
    std::int64_t seasonId = 0;
    int durationMs = 0;
    domain::SimulationResult result;
};

class SimulationRepository {
public:
    explicit SimulationRepository(drogon::orm::DbClientPtr db);

    // Run + all team results in ONE transaction: either everything is stored or nothing.
    // Returns the new run's id.
    [[nodiscard]] drogon::Task<std::int64_t> insertRun(NewSimulationRun run) const;

    [[nodiscard]] drogon::Task<std::optional<SimulationRunView>> findRun(std::int64_t runId) const;

    // Most recent run of a season, std::nullopt if there is none
    [[nodiscard]] drogon::Task<std::optional<SimulationRunView>> findLatest(
        std::int64_t seasonId) const;

private:
    drogon::orm::DbClientPtr db_;
};

}  // namespace matchday::repository
