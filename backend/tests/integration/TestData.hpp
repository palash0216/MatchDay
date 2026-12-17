#pragma once

#include <drogon/orm/DbClient.h>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace matchday::testing {

struct SeasonData {
    std::int64_t leagueId = 0;
    std::int64_t seasonId = 0;
    std::vector<std::int64_t> teamIds;  // in creation order
};

// Named fields instead of season(4, 1): which number was which?
struct SeasonSpec {
    int teams = 4;
    int relegationSpots = 2;
};

struct Score {
    int home = 0;
    int away = 0;
};

// Builders: each test creates exactly the data it needs, in one readable line.
// Plain SQL on purpose — test data must not depend on the code under test.
class TestData {
public:
    explicit TestData(drogon::orm::DbClientPtr db);

    std::int64_t club(const std::string& name, const std::string& city = "Weimar");
    std::int64_t team(std::int64_t clubId, const std::string& name);

    // League + season + spec.teams clubs/teams, all registered for the season
    SeasonData season(SeasonSpec spec = {});

    // kickoff as ISO 8601 text, e.g. "2026-08-08T15:00:00+02:00"
    // A score makes the match FINISHED, no score keeps it SCHEDULED.
    std::int64_t match(std::int64_t seasonId, int matchday, std::int64_t homeTeamId,
                       std::int64_t awayTeamId, const std::string& kickoff,
                       std::optional<Score> score = std::nullopt);

    std::int64_t player(const std::string& firstName, const std::string& lastName);
    void goal(std::int64_t matchId, std::int64_t playerId, std::int64_t teamId, int minute);

private:
    std::string unique(const std::string& prefix);

    drogon::orm::DbClientPtr db_;
    int counter_ = 0;
};

}  // namespace matchday::testing
