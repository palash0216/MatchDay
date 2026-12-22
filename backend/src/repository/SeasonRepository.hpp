#pragma once

#include <drogon/orm/DbClient.h>
#include <drogon/utils/coroutine.h>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "domain/FixtureGenerator.hpp"
#include "domain/MatchResult.hpp"
#include "domain/SeasonSimulator.hpp"

namespace matchday::repository {

// Small read models: exactly the data the API needs, nothing more.
struct TeamRef {
    std::int64_t id = 0;
    std::string name;
};

struct MatchView {
    std::int64_t id = 0;
    int matchday = 0;
    TeamRef homeTeam;
    TeamRef awayTeam;
    std::string kickoffAt;  // ISO 8601 in UTC, e.g. "2027-02-06T14:00:00Z"
    std::string status;     // SCHEDULED | FINISHED | ABANDONED
    std::optional<int> homeGoals;
    std::optional<int> awayGoals;
};

struct MatchPage {
    std::vector<MatchView> items;
    std::int64_t total = 0;  // all matching rows, not just this page
};

struct TopScorer {
    int rank = 0;
    std::int64_t playerId = 0;
    std::string firstName;
    std::string lastName;
    TeamRef team;
    int goals = 0;
};

// One season as the season list shows it (GET /seasons): enough to pick one and see
// its progress without loading tables or matches
struct SeasonSummary {
    std::int64_t id = 0;
    std::string name;  // "2024/25"
    std::int64_t leagueId = 0;
    std::string leagueName;
    std::string status;     // PLANNED, RUNNING, FINISHED
    std::string startDate;  // YYYY-MM-DD
    std::string endDate;
    int relegationSpots = 0;
    std::optional<std::string> source;  // "openligadb", or empty = hand-made
    int teams = 0;
    int matchesTotal = 0;
    int matchesFinished = 0;
};

enum class FixtureInsertOutcome : std::uint8_t { Created, SeasonNotFound, FixturesAlreadyExist };

class SeasonRepository {
public:
    explicit SeasonRepository(drogon::orm::DbClientPtr db);

    [[nodiscard]] drogon::Task<bool> exists(std::int64_t seasonId) const;

    // Newest first (start date), at most kMaxSeasonsListed
    [[nodiscard]] drogon::Task<std::vector<SeasonSummary>> listSeasons() const;
    [[nodiscard]] drogon::Task<std::optional<SeasonSummary>> findSeason(
        std::int64_t seasonId) const;
    static constexpr int kMaxSeasonsListed = 500;
    [[nodiscard]] drogon::Task<std::vector<TeamRef>> findTeams(std::int64_t seasonId) const;

    // Finished matches in the order they were played (needed for Elo later)
    [[nodiscard]] drogon::Task<std::vector<domain::MatchResult>> findFinishedResults(
        std::int64_t seasonId) const;

    // Matches still to be played (status SCHEDULED), in schedule order
    [[nodiscard]] drogon::Task<std::vector<domain::RemainingFixture>> findScheduledFixtures(
        std::int64_t seasonId) const;

    // std::nullopt if the season does not exist
    [[nodiscard]] drogon::Task<std::optional<int>> findRelegationSpots(std::int64_t seasonId) const;

    [[nodiscard]] drogon::Task<MatchPage> findMatches(std::int64_t seasonId,
                                                      std::optional<int> matchday, int limit,
                                                      int offset) const;

    [[nodiscard]] drogon::Task<std::vector<TopScorer>> findTopScorers(std::int64_t seasonId,
                                                                      int limit) const;

    // In ONE transaction: lock the season row, check there are no fixtures yet,
    // insert all of them. Kickoff of matchday k = firstKickoff + (k - 1) * daysBetween.
    [[nodiscard]] drogon::Task<FixtureInsertOutcome> insertFixturesIfNone(
        std::int64_t seasonId, std::vector<domain::Fixture> fixtures, std::string firstKickoff,
        int daysBetweenMatchdays) const;

private:
    drogon::orm::DbClientPtr db_;
};

}  // namespace matchday::repository
