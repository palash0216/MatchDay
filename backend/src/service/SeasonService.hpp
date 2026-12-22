#pragma once

#include <drogon/utils/coroutine.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "domain/LeagueTable.hpp"
#include "repository/SeasonRepository.hpp"

namespace matchday::service {

struct FixtureSummary {
    std::int64_t seasonId = 0;
    int matchesCreated = 0;
    int matchdays = 0;
};

struct StandingEntry {
    domain::StandingRow row;
    std::string teamName;
};

// Use cases around a season. Knows the rules and coordinates repository + domain;
// knows nothing about HTTP (errors are reported with service/ServiceErrors.hpp).
class SeasonService {
public:
    explicit SeasonService(std::shared_ptr<repository::SeasonRepository> seasons);

    // A1: throws NotFoundError, UnprocessableError (< 2 teams), ConflictError (already exist)
    [[nodiscard]] drogon::Task<FixtureSummary> generateFixtures(std::int64_t seasonId,
                                                                std::string firstKickoff,
                                                                int daysBetweenMatchdays) const;

    // All seasons, newest first (the frontend's entry point)
    [[nodiscard]] drogon::Task<std::vector<repository::SeasonSummary>> list() const;

    // One season: throws NotFoundError
    [[nodiscard]] drogon::Task<repository::SeasonSummary> find(std::int64_t seasonId) const;

    // G1: throws NotFoundError
    [[nodiscard]] drogon::Task<std::vector<StandingEntry>> standings(std::int64_t seasonId) const;

    // G2: throws NotFoundError
    [[nodiscard]] drogon::Task<repository::MatchPage> matches(std::int64_t seasonId,
                                                              std::optional<int> matchday,
                                                              int limit, int offset) const;

    // G3: throws NotFoundError
    [[nodiscard]] drogon::Task<std::vector<repository::TopScorer>> topScorers(std::int64_t seasonId,
                                                                              int limit) const;

private:
    drogon::Task<> requireSeason(std::int64_t seasonId) const;

    std::shared_ptr<repository::SeasonRepository> seasons_;
};

}  // namespace matchday::service
