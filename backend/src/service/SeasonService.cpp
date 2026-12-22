#include "service/SeasonService.hpp"

#include <algorithm>
#include <unordered_map>
#include <utility>

#include "domain/FixtureGenerator.hpp"
#include "service/ServiceErrors.hpp"

namespace matchday::service {

SeasonService::SeasonService(std::shared_ptr<repository::SeasonRepository> seasons)
    : seasons_(std::move(seasons)) {}

drogon::Task<> SeasonService::requireSeason(std::int64_t seasonId) const {
    if (!co_await seasons_->exists(seasonId)) {
        throw NotFoundError("Season " + std::to_string(seasonId) + " does not exist.");
    }
}

drogon::Task<std::vector<repository::SeasonSummary>> SeasonService::list() const {
    co_return co_await seasons_->listSeasons();
}

drogon::Task<repository::SeasonSummary> SeasonService::find(std::int64_t seasonId) const {
    auto season = co_await seasons_->findSeason(seasonId);
    if (!season) {
        throw NotFoundError("Season " + std::to_string(seasonId) + " does not exist.");
    }
    co_return std::move(*season);
}

drogon::Task<FixtureSummary> SeasonService::generateFixtures(std::int64_t seasonId,
                                                             std::string firstKickoff,
                                                             int daysBetweenMatchdays) const {
    co_await requireSeason(seasonId);

    // 1. Load the teams (repository)
    const auto teams = co_await seasons_->findTeams(seasonId);
    if (teams.size() < 2) {
        throw UnprocessableError("A season needs at least two registered teams.");
    }
    std::vector<std::int64_t> teamIds;
    teamIds.reserve(teams.size());
    for (const auto& team : teams) {
        teamIds.push_back(team.id);
    }

    // 2. Compute the schedule (pure domain logic, already unit-tested)
    auto fixtures = domain::generateDoubleRoundRobin(teamIds);
    int matchdays = 0;
    for (const auto& fixture : fixtures) {
        matchdays = std::max(matchdays, fixture.matchday);
    }
    const auto matchesCreated = static_cast<int>(fixtures.size());

    // 3. Store it (repository, one transaction)
    const auto outcome = co_await seasons_->insertFixturesIfNone(
        seasonId, std::move(fixtures), std::move(firstKickoff), daysBetweenMatchdays);

    switch (outcome) {
        case repository::FixtureInsertOutcome::SeasonNotFound:
            throw NotFoundError("Season " + std::to_string(seasonId) + " does not exist.");
        case repository::FixtureInsertOutcome::FixturesAlreadyExist:
            throw ConflictError("Fixtures for season " + std::to_string(seasonId) +
                                " have already been generated.");
        case repository::FixtureInsertOutcome::Created:
            break;
    }
    co_return FixtureSummary{
        .seasonId = seasonId, .matchesCreated = matchesCreated, .matchdays = matchdays};
}

drogon::Task<std::vector<StandingEntry>> SeasonService::standings(std::int64_t seasonId) const {
    co_await requireSeason(seasonId);

    const auto teams = co_await seasons_->findTeams(seasonId);
    const auto results = co_await seasons_->findFinishedResults(seasonId);

    std::vector<std::int64_t> teamIds;
    std::unordered_map<std::int64_t, std::string> names;
    teamIds.reserve(teams.size());
    for (const auto& team : teams) {
        teamIds.push_back(team.id);
        names.emplace(team.id, team.name);
    }

    // The ranking itself is the unit-tested domain function from Step 2
    const auto table = domain::computeStandings(teamIds, results);

    std::vector<StandingEntry> entries;
    entries.reserve(table.size());
    for (const auto& row : table) {
        entries.push_back({.row = row, .teamName = names.at(row.teamId)});
    }
    co_return entries;
}

drogon::Task<repository::MatchPage> SeasonService::matches(std::int64_t seasonId,
                                                           std::optional<int> matchday, int limit,
                                                           int offset) const {
    co_await requireSeason(seasonId);
    co_return co_await seasons_->findMatches(seasonId, matchday, limit, offset);
}

drogon::Task<std::vector<repository::TopScorer>> SeasonService::topScorers(std::int64_t seasonId,
                                                                           int limit) const {
    co_await requireSeason(seasonId);
    co_return co_await seasons_->findTopScorers(seasonId, limit);
}

}  // namespace matchday::service
