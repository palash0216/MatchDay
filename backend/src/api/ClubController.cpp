#include "api/ClubController.hpp"

#include <charconv>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "api/Problem.hpp"

namespace matchday::api {

namespace {

Json::Value toJson(const domain::Club& club) {
    Json::Value json;
    json["id"] = static_cast<Json::Int64>(club.id);
    json["name"] = club.name;
    json["city"] = club.city ? Json::Value(*club.city) : Json::Value(Json::nullValue);
    return json;
}

// "42" -> 42, anything else (e.g. "abc", "4x2", "") -> std::nullopt
std::optional<std::int64_t> parseId(const std::string& text) {
    std::int64_t value = 0;
    const auto* end = std::to_address(text.cend());
    const auto [ptr, ec] = std::from_chars(text.data(), end, value);
    if (ec != std::errc{} || ptr != end || value <= 0) {
        return std::nullopt;
    }
    return value;
}

}  // namespace

ClubController::ClubController(std::shared_ptr<repository::ClubRepository> clubs)
    : clubs_(std::move(clubs)) {}

drogon::Task<drogon::HttpResponsePtr> ClubController::list(drogon::HttpRequestPtr /*req*/) const {
    const auto clubs = co_await clubs_->findAll();

    Json::Value body(Json::arrayValue);
    for (const auto& club : clubs) {
        body.append(toJson(club));
    }
    co_return drogon::HttpResponse::newHttpJsonResponse(body);
}

drogon::Task<drogon::HttpResponsePtr> ClubController::get(drogon::HttpRequestPtr /*req*/,
                                                          std::string id) const {
    const auto clubId = parseId(id);
    if (!clubId) {
        co_return makeProblem({.status = drogon::k400BadRequest,
                               .type = "invalid-id",
                               .title = "Invalid id",
                               .detail = "'" + id + "' is not a valid club id."});
    }
    const auto club = co_await clubs_->findById(*clubId);
    if (!club) {
        co_return makeProblem({.status = drogon::k404NotFound,
                               .type = "club-not-found",
                               .title = "Club not found",
                               .detail = "No club with id " + id + "."});
    }
    co_return drogon::HttpResponse::newHttpJsonResponse(toJson(*club));
}

drogon::Task<drogon::HttpResponsePtr> ClubController::create(drogon::HttpRequestPtr req) const {
    // 1. Validate the input (400 if malformed)
    const auto json = req->getJsonObject();
    if (!json || !(*json)["name"].isString() || (*json)["name"].asString().empty()) {
        co_return makeProblem(
            {.status = drogon::k400BadRequest,
             .type = "invalid-request",
             .title = "Invalid request",
             .detail = "Body must be JSON with a non-empty string field 'name'."});
    }
    std::string name = (*json)["name"].asString();
    std::optional<std::string> city;
    if ((*json)["city"].isString()) {
        city = (*json)["city"].asString();
    }

    // 2. Store it (409 if the name already exists: UNIQUE constraint in the schema)
    const auto club = co_await clubs_->create(std::move(name), std::move(city));
    if (!club) {
        co_return makeProblem({.status = drogon::k409Conflict,
                               .type = "club-exists",
                               .title = "Club already exists",
                               .detail = "A club with this name already exists."});
    }

    auto response = drogon::HttpResponse::newHttpJsonResponse(toJson(*club));
    response->setStatusCode(drogon::k201Created);
    response->addHeader("Location", "/api/v1/clubs/" + std::to_string(club->id));
    co_return response;
}

}  // namespace matchday::api
