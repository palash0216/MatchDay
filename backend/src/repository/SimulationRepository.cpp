#include "repository/SimulationRepository.hpp"

#include <json/json.h>

#include <format>
#include <sstream>
#include <stdexcept>
#include <utility>

#include "repository/TransactionCommit.hpp"

namespace matchday::repository {

namespace {

// [0.25, 0.5, 0.25] <-> JSON text, stored in a JSONB column
std::string toJsonArray(const std::vector<double>& values) {
    Json::Value array(Json::arrayValue);
    for (const double value : values) {
        array.append(value);
    }
    Json::StreamWriterBuilder writer;
    writer["indentation"] = "";
    return Json::writeString(writer, array);
}

// Doubles are sent to PostgreSQL as text. Older Drogon versions format them with
// std::to_string (6 decimals: 1/3 -> 0.333333); 17 significant digits are enough for
// any double to survive the round trip exactly. Doing it here makes us independent
// of the Drogon version (found by SimulationRepositoryTest.NumbersSurviveTheDatabaseExactly).
std::string exactDouble(double value) {
    return std::format("{:.17g}", value);
}

std::vector<double> fromJsonArray(const std::string& text) {
    Json::CharReaderBuilder builder;
    Json::Value array;
    std::string errors;
    std::istringstream stream(text);
    if (!Json::parseFromStream(builder, stream, &array, &errors) || !array.isArray()) {
        throw std::runtime_error("Invalid position_probabilities in database: " + errors);
    }
    std::vector<double> values;
    values.reserve(array.size());
    for (const auto& value : array) {
        values.push_back(value.asDouble());
    }
    return values;
}

}  // namespace

SimulationRepository::SimulationRepository(drogon::orm::DbClientPtr db) : db_(std::move(db)) {}

drogon::Task<std::int64_t> SimulationRepository::insertRun(NewSimulationRun run) const {
    auto transaction = co_await db_->newTransactionCoro();

    const auto inserted = co_await transaction->execSqlCoro(
        "INSERT INTO simulation_run (season_id, iterations, seed, duration_ms) "
        "VALUES ($1, $2, $3, $4) RETURNING id",
        run.seasonId, run.result.iterations, static_cast<std::int64_t>(run.result.seed),
        run.durationMs);
    const auto runId = inserted[0]["id"].as<std::int64_t>();

    for (const auto& team : run.result.teams) {
        co_await transaction->execSqlCoro(
            "INSERT INTO simulation_result (run_id, team_id, p_title, p_relegation, "
            "  expected_points, average_position, position_probabilities) "
            "VALUES ($1, $2, $3::float8, $4::float8, $5::float8, $6::float8, $7::jsonb)",
            runId, team.teamId, exactDouble(team.pTitle), exactDouble(team.pRelegation),
            exactDouble(team.expectedPoints), exactDouble(team.averagePosition),
            toJsonArray(team.positionProbabilities));
    }
    // Wait for COMMIT before returning: the caller reads the run back right away
    co_await commit(std::move(transaction));
    co_return runId;
}

drogon::Task<std::optional<SimulationRunView>> SimulationRepository::findRun(
    std::int64_t runId) const {
    const auto runs = co_await db_->execSqlCoro(
        "SELECT id, season_id, iterations, seed, duration_ms, "
        "       to_char(created_at AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') "
        "           AS created_at "
        "FROM simulation_run WHERE id = $1",
        runId);
    if (runs.empty()) {
        co_return std::nullopt;
    }

    SimulationRunView view{.id = runs[0]["id"].as<std::int64_t>(),
                           .seasonId = runs[0]["season_id"].as<std::int64_t>(),
                           .iterations = runs[0]["iterations"].as<int>(),
                           .seed = runs[0]["seed"].as<std::int64_t>(),
                           .createdAt = runs[0]["created_at"].as<std::string>(),
                           .durationMs = runs[0]["duration_ms"].as<int>(),
                           .results = {}};

    // ::text: get the JSONB back as plain JSON text
    const auto rows = co_await db_->execSqlCoro(
        "SELECT r.team_id, t.name AS team_name, r.p_title, r.p_relegation, "
        "       r.expected_points, r.average_position, "
        "       r.position_probabilities::text AS position_probabilities "
        "FROM simulation_result r JOIN team t ON t.id = r.team_id "
        "WHERE r.run_id = $1 "
        "ORDER BY r.average_position, r.team_id",
        runId);
    view.results.reserve(rows.size());
    for (const auto& row : rows) {
        view.results.push_back({
            .team = {.id = row["team_id"].as<std::int64_t>(),
                     .name = row["team_name"].as<std::string>()},
            .pTitle = row["p_title"].as<double>(),
            .pRelegation = row["p_relegation"].as<double>(),
            .expectedPoints = row["expected_points"].as<double>(),
            .averagePosition = row["average_position"].as<double>(),
            .positionProbabilities = fromJsonArray(row["position_probabilities"].as<std::string>()),
        });
    }
    co_return view;
}

drogon::Task<std::optional<SimulationRunView>> SimulationRepository::findLatest(
    std::int64_t seasonId) const {
    // Uses index ix_simrun_season_created (season_id, created_at DESC) from V001
    const auto latest = co_await db_->execSqlCoro(
        "SELECT id FROM simulation_run WHERE season_id = $1 "
        "ORDER BY created_at DESC, id DESC LIMIT 1",
        seasonId);
    if (latest.empty()) {
        co_return std::nullopt;
    }
    co_return co_await findRun(latest[0]["id"].as<std::int64_t>());
}

}  // namespace matchday::repository
