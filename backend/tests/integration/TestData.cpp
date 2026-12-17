#include "TestData.hpp"

#include <utility>

namespace matchday::testing {

TestData::TestData(drogon::orm::DbClientPtr db) : db_(std::move(db)) {}

std::string TestData::unique(const std::string& prefix) {
    return prefix + " " + std::to_string(++counter_);
}

std::int64_t TestData::club(const std::string& name, const std::string& city) {
    return db_
        ->execSqlSync("INSERT INTO club (name, city) VALUES ($1, $2) RETURNING id", name,
                      city)[0]["id"]
        .as<std::int64_t>();
}

std::int64_t TestData::team(std::int64_t clubId, const std::string& name) {
    return db_
        ->execSqlSync("INSERT INTO team (club_id, name) VALUES ($1, $2) RETURNING id", clubId,
                      name)[0]["id"]
        .as<std::int64_t>();
}

SeasonData TestData::season(SeasonSpec spec) {
    SeasonData data;
    data.leagueId = db_->execSqlSync("INSERT INTO league (name) VALUES ($1) RETURNING id",
                                     unique("League"))[0]["id"]
                        .as<std::int64_t>();
    data.seasonId = db_->execSqlSync(
                           "INSERT INTO season (league_id, name, start_date, end_date, "
                           "relegation_spots) "
                           "VALUES ($1, '2026/27', '2026-08-01', '2027-06-30', $2) RETURNING id",
                           data.leagueId, spec.relegationSpots)[0]["id"]
                        .as<std::int64_t>();

    for (int i = 0; i < spec.teams; ++i) {
        const auto name = unique("Team");
        const auto teamId = team(club(name + " Club"), name);
        db_->execSqlSync("INSERT INTO season_team (season_id, team_id) VALUES ($1, $2)",
                         data.seasonId, teamId);
        data.teamIds.push_back(teamId);
    }
    return data;
}

std::int64_t TestData::match(std::int64_t seasonId, int matchday, std::int64_t homeTeamId,
                             std::int64_t awayTeamId, const std::string& kickoff,
                             std::optional<Score> score) {
    if (score) {
        return db_
            ->execSqlSync(
                "INSERT INTO match (season_id, matchday, home_team_id, away_team_id, "
                "  kickoff_at, status, home_goals, away_goals) "
                "VALUES ($1, $2, $3, $4, $5::timestamptz, 'FINISHED', $6, $7) RETURNING id",
                seasonId, matchday, homeTeamId, awayTeamId, kickoff, score->home,
                score->away)[0]["id"]
            .as<std::int64_t>();
    }
    return db_
        ->execSqlSync(
            "INSERT INTO match (season_id, matchday, home_team_id, away_team_id, kickoff_at) "
            "VALUES ($1, $2, $3, $4, $5::timestamptz) RETURNING id",
            seasonId, matchday, homeTeamId, awayTeamId, kickoff)[0]["id"]
        .as<std::int64_t>();
}

std::int64_t TestData::player(const std::string& firstName, const std::string& lastName) {
    return db_
        ->execSqlSync("INSERT INTO player (first_name, last_name) VALUES ($1, $2) RETURNING id",
                      firstName, lastName)[0]["id"]
        .as<std::int64_t>();
}

void TestData::goal(std::int64_t matchId, std::int64_t playerId, std::int64_t teamId, int minute) {
    db_->execSqlSync(
        "INSERT INTO match_event (match_id, player_id, team_id, type, minute) "
        "VALUES ($1, $2, $3, 'GOAL', $4)",
        matchId, playerId, teamId, minute);
}

}  // namespace matchday::testing
