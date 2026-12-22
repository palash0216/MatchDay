#include "api/SeasonController.hpp"

#include <charconv>
#include <memory>
#include <optional>
#include <regex>
#include <string>
#include <system_error>
#include <utility>

#include "api/Problem.hpp"
#include "api/RequestParsing.hpp"

namespace matchday::api {

namespace {

drogon::HttpResponsePtr invalidId(const std::string& id) {
    return makeProblem({.status = drogon::k400BadRequest,
                        .type = "invalid-id",
                        .title = "Invalid id",
                        .detail = "'" + id + "' is not a valid season id."});
}

drogon::HttpResponsePtr badRequest(const std::string& detail) {
    return makeProblem({.status = drogon::k400BadRequest,
                        .type = "invalid-request",
                        .title = "Invalid request",
                        .detail = detail});
}

// Rules for one integer query parameter (a struct, so the three ints can't be mixed up)
struct IntRule {
    int fallback = 0;  // used when the parameter is missing
    int min = 0;
    int max = 0;
};

// Query parameter as int: missing -> rule.fallback; invalid or out of range -> std::nullopt
std::optional<int> intParameter(const drogon::HttpRequestPtr& req, const std::string& name,
                                const IntRule& rule) {
    const auto& text = req->getParameter(name);
    if (text.empty()) {
        return rule.fallback;
    }
    int value = 0;
    const auto* end = std::to_address(text.cend());
    const auto [ptr, ec] = std::from_chars(text.data(), end, value);
    if (ec != std::errc{} || ptr != end || value < rule.min || value > rule.max) {
        return std::nullopt;
    }
    return value;
}

Json::Value teamJson(const repository::TeamRef& team) {
    Json::Value json;
    json["id"] = static_cast<Json::Int64>(team.id);
    json["name"] = team.name;
    return json;
}

Json::Value optionalIntJson(const std::optional<int>& value) {
    return value ? Json::Value(*value) : Json::Value(Json::nullValue);
}

// The same shape for the list and for one season, so the frontend has one type
Json::Value seasonJson(const repository::SeasonSummary& season) {
    Json::Value json;
    json["id"] = static_cast<Json::Int64>(season.id);
    json["name"] = season.name;
    json["league"]["id"] = static_cast<Json::Int64>(season.leagueId);
    json["league"]["name"] = season.leagueName;
    json["status"] = season.status;
    json["startDate"] = season.startDate;
    json["endDate"] = season.endDate;
    json["relegationSpots"] = season.relegationSpots;
    json["source"] = season.source ? Json::Value(*season.source) : Json::Value(Json::nullValue);
    json["teams"] = season.teams;
    json["matches"]["total"] = season.matchesTotal;
    json["matches"]["finished"] = season.matchesFinished;
    return json;
}

}  // namespace

SeasonController::SeasonController(std::shared_ptr<service::SeasonService> seasons)
    : seasons_(std::move(seasons)) {}

// GET /api/v1/seasons
drogon::Task<drogon::HttpResponsePtr> SeasonController::list(drogon::HttpRequestPtr /*req*/) const {
    Json::Value body(Json::arrayValue);
    for (const auto& season : co_await seasons_->list()) {
        body.append(seasonJson(season));
    }
    co_return drogon::HttpResponse::newHttpJsonResponse(body);
}

// GET /api/v1/seasons/{id}
drogon::Task<drogon::HttpResponsePtr> SeasonController::find(drogon::HttpRequestPtr /*req*/,
                                                             std::string id) const {
    const auto seasonId = parsePositiveId(id);
    if (!seasonId) {
        co_return invalidId(id);
    }
    co_return drogon::HttpResponse::newHttpJsonResponse(
        seasonJson(co_await seasons_->find(*seasonId)));
}

// POST /api/v1/seasons/{id}/fixtures   (A1)
drogon::Task<drogon::HttpResponsePtr> SeasonController::generateFixtures(drogon::HttpRequestPtr req,
                                                                         std::string id) const {
    const auto seasonId = parsePositiveId(id);
    if (!seasonId) {
        co_return invalidId(id);
    }

    const auto json = req->getJsonObject();
    if (!json || !(*json)["firstKickoff"].isString()) {
        co_return badRequest("Body must be JSON with 'firstKickoff' (ISO 8601 date-time).");
    }
    // e.g. 2027-02-06T15:00:00+01:00  or  2027-02-06T14:00:00Z
    static const std::regex isoDateTime(
        R"(\d{4}-\d{2}-\d{2}T\d{2}:\d{2}(:\d{2})?(Z|[+-]\d{2}:\d{2}))");
    std::string firstKickoff = (*json)["firstKickoff"].asString();
    if (!std::regex_match(firstKickoff, isoDateTime)) {
        co_return badRequest("'firstKickoff' must look like 2027-02-06T15:00:00+01:00.");
    }
    int days = 7;
    if (json->isMember("daysBetweenMatchdays")) {
        const auto& value = (*json)["daysBetweenMatchdays"];
        if (!value.isInt() || value.asInt() < 1 || value.asInt() > 60) {
            co_return badRequest("'daysBetweenMatchdays' must be an integer from 1 to 60.");
        }
        days = value.asInt();
    }

    const auto summary =
        co_await seasons_->generateFixtures(*seasonId, std::move(firstKickoff), days);

    Json::Value body;
    body["seasonId"] = static_cast<Json::Int64>(summary.seasonId);
    body["matchesCreated"] = summary.matchesCreated;
    body["matchdays"] = summary.matchdays;
    auto response = drogon::HttpResponse::newHttpJsonResponse(body);
    response->setStatusCode(drogon::k201Created);
    response->addHeader("Location", "/api/v1/seasons/" + id + "/matches");
    co_return response;
}

// GET /api/v1/seasons/{id}/standings   (G1)
drogon::Task<drogon::HttpResponsePtr> SeasonController::standings(drogon::HttpRequestPtr /*req*/,
                                                                  std::string id) const {
    const auto seasonId = parsePositiveId(id);
    if (!seasonId) {
        co_return invalidId(id);
    }

    const auto entries = co_await seasons_->standings(*seasonId);

    Json::Value body(Json::arrayValue);
    for (const auto& [row, teamName] : entries) {
        Json::Value json;
        json["position"] = row.position;
        json["team"] = teamJson({.id = row.teamId, .name = teamName});
        json["played"] = row.played;
        json["won"] = row.won;
        json["drawn"] = row.drawn;
        json["lost"] = row.lost;
        json["goalsFor"] = row.goalsFor;
        json["goalsAgainst"] = row.goalsAgainst;
        json["goalDifference"] = row.goalDifference();
        json["points"] = row.points();
        body.append(json);
    }
    co_return drogon::HttpResponse::newHttpJsonResponse(body);
}

// GET /api/v1/seasons/{id}/matches?matchday=3&limit=20&offset=0   (G2)
drogon::Task<drogon::HttpResponsePtr> SeasonController::matches(drogon::HttpRequestPtr req,
                                                                std::string id) const {
    const auto seasonId = parsePositiveId(id);
    if (!seasonId) {
        co_return invalidId(id);
    }
    const auto limit = intParameter(req, "limit", {.fallback = 20, .min = 1, .max = 100});
    const auto offset = intParameter(req, "offset", {.fallback = 0, .min = 0, .max = 1'000'000});
    if (!limit || !offset) {
        co_return badRequest("'limit' must be 1-100 and 'offset' must be >= 0.");
    }
    std::optional<int> matchday;
    if (!req->getParameter("matchday").empty()) {
        matchday = intParameter(req, "matchday", {.fallback = 0, .min = 1, .max = 1000});
        if (!matchday) {
            co_return badRequest("'matchday' must be a positive integer.");
        }
    }

    const auto page = co_await seasons_->matches(*seasonId, matchday, *limit, *offset);

    Json::Value items(Json::arrayValue);
    for (const auto& match : page.items) {
        Json::Value json;
        json["id"] = static_cast<Json::Int64>(match.id);
        json["seasonId"] = static_cast<Json::Int64>(*seasonId);
        json["matchday"] = match.matchday;
        json["homeTeam"] = teamJson(match.homeTeam);
        json["awayTeam"] = teamJson(match.awayTeam);
        json["kickoffAt"] = match.kickoffAt;
        json["status"] = match.status;
        json["homeGoals"] = optionalIntJson(match.homeGoals);
        json["awayGoals"] = optionalIntJson(match.awayGoals);
        items.append(json);
    }
    Json::Value body;
    body["items"] = items;
    body["page"]["limit"] = *limit;
    body["page"]["offset"] = *offset;
    body["page"]["total"] = static_cast<Json::Int64>(page.total);
    co_return drogon::HttpResponse::newHttpJsonResponse(body);
}

// GET /api/v1/seasons/{id}/top-scorers?limit=10   (G3)
drogon::Task<drogon::HttpResponsePtr> SeasonController::topScorers(drogon::HttpRequestPtr req,
                                                                   std::string id) const {
    const auto seasonId = parsePositiveId(id);
    if (!seasonId) {
        co_return invalidId(id);
    }
    const auto limit = intParameter(req, "limit", {.fallback = 10, .min = 1, .max = 50});
    if (!limit) {
        co_return badRequest("'limit' must be an integer from 1 to 50.");
    }

    const auto scorers = co_await seasons_->topScorers(*seasonId, *limit);

    Json::Value body(Json::arrayValue);
    for (const auto& scorer : scorers) {
        Json::Value json;
        json["rank"] = scorer.rank;
        json["player"]["id"] = static_cast<Json::Int64>(scorer.playerId);
        json["player"]["firstName"] = scorer.firstName;
        json["player"]["lastName"] = scorer.lastName;
        json["team"] = teamJson(scorer.team);
        json["goals"] = scorer.goals;
        body.append(json);
    }
    co_return drogon::HttpResponse::newHttpJsonResponse(body);
}

}  // namespace matchday::api
