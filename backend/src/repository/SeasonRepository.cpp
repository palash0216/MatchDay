#include "repository/SeasonRepository.hpp"

#include <utility>

#include "repository/TransactionCommit.hpp"

namespace matchday::repository {

namespace {

std::optional<int> optionalInt(const drogon::orm::Field& field) {
    if (field.isNull()) {
        return std::nullopt;
    }
    return field.as<int>();
}

}  // namespace

SeasonRepository::SeasonRepository(drogon::orm::DbClientPtr db) : db_(std::move(db)) {}

drogon::Task<bool> SeasonRepository::exists(std::int64_t seasonId) const {
    const auto result = co_await db_->execSqlCoro("SELECT 1 FROM season WHERE id = $1", seasonId);
    co_return !result.empty();
}

namespace {

// Counts as correlated subqueries: one row per season, no GROUP BY over a join of
// teams x matches (which would multiply the rows and the counts)
constexpr const char* kSeasonSummarySql =
    "SELECT s.id, s.name, s.league_id, l.name AS league_name, s.status, "
    "  s.start_date::text AS start_date, s.end_date::text AS end_date, s.relegation_spots, "
    "  s.external_source, "
    "  (SELECT count(*) FROM season_team st WHERE st.season_id = s.id) AS teams, "
    "  (SELECT count(*) FROM match m WHERE m.season_id = s.id) AS matches_total, "
    "  (SELECT count(*) FROM match m WHERE m.season_id = s.id AND m.status = 'FINISHED') "
    "    AS matches_finished "
    "FROM season s JOIN league l ON l.id = s.league_id ";

SeasonSummary toSummary(const drogon::orm::Row& row) {
    SeasonSummary season;
    season.id = row["id"].as<std::int64_t>();
    season.name = row["name"].as<std::string>();
    season.leagueId = row["league_id"].as<std::int64_t>();
    season.leagueName = row["league_name"].as<std::string>();
    season.status = row["status"].as<std::string>();
    season.startDate = row["start_date"].as<std::string>();
    season.endDate = row["end_date"].as<std::string>();
    season.relegationSpots = row["relegation_spots"].as<int>();
    if (!row["external_source"].isNull()) {
        season.source = row["external_source"].as<std::string>();
    }
    season.teams = row["teams"].as<int>();
    season.matchesTotal = row["matches_total"].as<int>();
    season.matchesFinished = row["matches_finished"].as<int>();
    return season;
}

}  // namespace

drogon::Task<std::vector<SeasonSummary>> SeasonRepository::listSeasons() const {
    const auto result = co_await db_->execSqlCoro(
        std::string(kSeasonSummarySql) + "ORDER BY s.start_date DESC, s.id DESC LIMIT $1::int",
        kMaxSeasonsListed);
    std::vector<SeasonSummary> seasons;
    seasons.reserve(result.size());
    for (const auto& row : result) {
        seasons.push_back(toSummary(row));
    }
    co_return seasons;
}

drogon::Task<std::optional<SeasonSummary>> SeasonRepository::findSeason(
    std::int64_t seasonId) const {
    const auto result =
        co_await db_->execSqlCoro(std::string(kSeasonSummarySql) + "WHERE s.id = $1", seasonId);
    if (result.empty()) {
        co_return std::nullopt;
    }
    co_return toSummary(result[0]);
}

drogon::Task<std::vector<TeamRef>> SeasonRepository::findTeams(std::int64_t seasonId) const {
    const auto result = co_await db_->execSqlCoro(
        "SELECT t.id, t.name FROM season_team st "
        "JOIN team t ON t.id = st.team_id "
        "WHERE st.season_id = $1 ORDER BY t.id",
        seasonId);

    std::vector<TeamRef> teams;
    teams.reserve(result.size());
    for (const auto& row : result) {
        teams.push_back(
            {.id = row["id"].as<std::int64_t>(), .name = row["name"].as<std::string>()});
    }
    co_return teams;
}

drogon::Task<std::vector<domain::MatchResult>> SeasonRepository::findFinishedResults(
    std::int64_t seasonId) const {
    const auto result = co_await db_->execSqlCoro(
        "SELECT home_team_id, away_team_id, home_goals, away_goals FROM match "
        "WHERE season_id = $1 AND status = 'FINISHED' "
        "ORDER BY kickoff_at, id",
        seasonId);

    std::vector<domain::MatchResult> results;
    results.reserve(result.size());
    for (const auto& row : result) {
        results.push_back({.homeTeamId = row["home_team_id"].as<std::int64_t>(),
                           .awayTeamId = row["away_team_id"].as<std::int64_t>(),
                           .homeGoals = row["home_goals"].as<int>(),
                           .awayGoals = row["away_goals"].as<int>()});
    }
    co_return results;
}

drogon::Task<std::vector<domain::RemainingFixture>> SeasonRepository::findScheduledFixtures(
    std::int64_t seasonId) const {
    const auto result = co_await db_->execSqlCoro(
        "SELECT home_team_id, away_team_id FROM match "
        "WHERE season_id = $1 AND status = 'SCHEDULED' "
        "ORDER BY matchday, kickoff_at, id",
        seasonId);

    std::vector<domain::RemainingFixture> fixtures;
    fixtures.reserve(result.size());
    for (const auto& row : result) {
        fixtures.push_back({.homeTeamId = row["home_team_id"].as<std::int64_t>(),
                            .awayTeamId = row["away_team_id"].as<std::int64_t>()});
    }
    co_return fixtures;
}

drogon::Task<std::optional<int>> SeasonRepository::findRelegationSpots(
    std::int64_t seasonId) const {
    const auto result =
        co_await db_->execSqlCoro("SELECT relegation_spots FROM season WHERE id = $1", seasonId);
    if (result.empty()) {
        co_return std::nullopt;
    }
    co_return result[0]["relegation_spots"].as<int>();
}

drogon::Task<MatchPage> SeasonRepository::findMatches(std::int64_t seasonId,
                                                      std::optional<int> matchday, int limit,
                                                      int offset) const {
    // count(*) OVER () = total number of matching rows, computed in the same query
    const auto result = co_await db_->execSqlCoro(
        "SELECT m.id, m.matchday, m.status, m.home_goals, m.away_goals, "
        "       to_char(m.kickoff_at AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') "
        "           AS kickoff_at, "
        "       h.id AS home_id, h.name AS home_name, a.id AS away_id, a.name AS away_name, "
        "       count(*) OVER () AS total "
        "FROM match m "
        "JOIN team h ON h.id = m.home_team_id "
        "JOIN team a ON a.id = m.away_team_id "
        "WHERE m.season_id = $1 AND ($2::int IS NULL OR m.matchday = $2::int) "
        "ORDER BY m.matchday, m.kickoff_at, m.id "
        "LIMIT $3::int OFFSET $4::int",
        seasonId, matchday, limit, offset);

    MatchPage page;
    page.items.reserve(result.size());
    for (const auto& row : result) {
        page.total = row["total"].as<std::int64_t>();
        page.items.push_back({
            .id = row["id"].as<std::int64_t>(),
            .matchday = row["matchday"].as<int>(),
            .homeTeam = {.id = row["home_id"].as<std::int64_t>(),
                         .name = row["home_name"].as<std::string>()},
            .awayTeam = {.id = row["away_id"].as<std::int64_t>(),
                         .name = row["away_name"].as<std::string>()},
            .kickoffAt = row["kickoff_at"].as<std::string>(),
            .status = row["status"].as<std::string>(),
            .homeGoals = optionalInt(row["home_goals"]),
            .awayGoals = optionalInt(row["away_goals"]),
        });
    }
    co_return page;
}

drogon::Task<std::vector<TopScorer>> SeasonRepository::findTopScorers(std::int64_t seasonId,
                                                                      int limit) const {
    // Aggregation is the database's strength: GROUP BY + a window function for the rank.
    // RANK(): players with the same number of goals share a rank (1, 2, 2, 4, ...).
    const auto result = co_await db_->execSqlCoro(
        "SELECT RANK() OVER (ORDER BY count(*) DESC) AS rank, "
        "       p.id AS player_id, p.first_name, p.last_name, "
        "       t.id AS team_id, t.name AS team_name, count(*) AS goals "
        "FROM match_event e "
        "JOIN match m  ON m.id = e.match_id "
        "JOIN player p ON p.id = e.player_id "
        "JOIN team t   ON t.id = e.team_id "
        "WHERE m.season_id = $1 AND e.type = 'GOAL' "
        "GROUP BY p.id, p.first_name, p.last_name, t.id, t.name "
        "ORDER BY goals DESC, p.last_name, p.first_name "
        "LIMIT $2::int",
        seasonId, limit);

    std::vector<TopScorer> scorers;
    scorers.reserve(result.size());
    for (const auto& row : result) {
        scorers.push_back({.rank = row["rank"].as<int>(),
                           .playerId = row["player_id"].as<std::int64_t>(),
                           .firstName = row["first_name"].as<std::string>(),
                           .lastName = row["last_name"].as<std::string>(),
                           .team = {.id = row["team_id"].as<std::int64_t>(),
                                    .name = row["team_name"].as<std::string>()},
                           .goals = row["goals"].as<int>()});
    }
    co_return scorers;
}

drogon::Task<FixtureInsertOutcome> SeasonRepository::insertFixturesIfNone(
    std::int64_t seasonId, std::vector<domain::Fixture> fixtures, std::string firstKickoff,
    int daysBetweenMatchdays) const {
    // Everything below runs in ONE transaction: committed by commit() at the end,
    // rolled back automatically if any statement fails.
    auto transaction = co_await db_->newTransactionCoro();

    // FOR UPDATE locks the season row: a second request for the same season waits here
    // until we are done, so two clicks on "generate" can never create fixtures twice.
    const auto season = co_await transaction->execSqlCoro(
        "SELECT id FROM season WHERE id = $1 FOR UPDATE", seasonId);
    if (season.empty()) {
        co_return FixtureInsertOutcome::SeasonNotFound;
    }

    const auto existing = co_await transaction->execSqlCoro(
        "SELECT count(*) AS n FROM match WHERE season_id = $1", seasonId);
    if (existing[0]["n"].as<std::int64_t>() > 0) {
        co_return FixtureInsertOutcome::FixturesAlreadyExist;
    }

    for (const auto& fixture : fixtures) {
        // Date arithmetic is done by PostgreSQL, on the LOCAL wall clock of the league:
        // 15:00 in August stays 15:00 in November, even though summer time ended in between.
        co_await transaction->execSqlCoro(
            "INSERT INTO match (season_id, matchday, home_team_id, away_team_id, kickoff_at) "
            "VALUES ($1, $2, $3, $4, "
            "  (($5::timestamptz AT TIME ZONE 'Europe/Berlin') "
            "     + make_interval(days => $6::int)) AT TIME ZONE 'Europe/Berlin')",
            seasonId, fixture.matchday, fixture.homeTeamId, fixture.awayTeamId, firstKickoff,
            (fixture.matchday - 1) * daysBetweenMatchdays);
    }
    // Only answer "created" once the fixtures are really committed, so a client that
    // immediately calls GET /matches sees them
    co_await commit(std::move(transaction));
    co_return FixtureInsertOutcome::Created;
}

}  // namespace matchday::repository
