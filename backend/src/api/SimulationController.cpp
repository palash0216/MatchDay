#include "api/SimulationController.hpp"

#include <limits>
#include <optional>
#include <utility>

#include "api/Problem.hpp"
#include "api/RequestParsing.hpp"

namespace matchday::api {

namespace {

constexpr int kMinIterations = 1'000;
constexpr int kMaxIterations = 1'000'000;

drogon::HttpResponsePtr badRequest(const std::string& detail) {
    return makeProblem({.status = drogon::k400BadRequest,
                        .type = "invalid-request",
                        .title = "Invalid request",
                        .detail = detail});
}

drogon::HttpResponsePtr invalidId(const std::string& id) {
    return makeProblem({.status = drogon::k400BadRequest,
                        .type = "invalid-id",
                        .title = "Invalid id",
                        .detail = "'" + id + "' is not a valid season id."});
}

Json::Value runJson(const repository::SimulationRunView& run) {
    Json::Value body;
    body["id"] = static_cast<Json::Int64>(run.id);
    body["seasonId"] = static_cast<Json::Int64>(run.seasonId);
    body["iterations"] = run.iterations;
    body["seed"] = static_cast<Json::Int64>(run.seed);
    body["createdAt"] = run.createdAt;
    body["durationMs"] = run.durationMs;
    body["results"] = Json::Value(Json::arrayValue);
    for (const auto& team : run.results) {
        Json::Value json;
        json["team"]["id"] = static_cast<Json::Int64>(team.team.id);
        json["team"]["name"] = team.team.name;
        json["pTitle"] = team.pTitle;
        json["pRelegation"] = team.pRelegation;
        json["expectedPoints"] = team.expectedPoints;
        json["averagePosition"] = team.averagePosition;
        json["positionProbabilities"] = Json::Value(Json::arrayValue);
        for (const double probability : team.positionProbabilities) {
            json["positionProbabilities"].append(probability);
        }
        body["results"].append(json);
    }
    return body;
}

}  // namespace

SimulationController::SimulationController(std::shared_ptr<service::SimulationService> simulations)
    : simulations_(std::move(simulations)) {}

// POST /api/v1/seasons/{id}/simulations   body (optional): {"iterations": 100000, "seed": 42}
drogon::Task<drogon::HttpResponsePtr> SimulationController::start(drogon::HttpRequestPtr req,
                                                                  std::string id) const {
    const auto seasonId = parsePositiveId(id);
    if (!seasonId) {
        co_return invalidId(id);
    }

    // The body is optional: no body = all defaults
    service::SimulationRequest request;
    if (!req->body().empty()) {
        const auto json = req->getJsonObject();
        if (!json || !json->isObject()) {
            co_return badRequest("Body must be a JSON object.");
        }
        if (json->isMember("iterations")) {
            const auto& value = (*json)["iterations"];
            if (!value.isInt() || value.asInt() < kMinIterations ||
                value.asInt() > kMaxIterations) {
                co_return badRequest("'iterations' must be an integer from 1000 to 1000000.");
            }
            request.iterations = value.asInt();
        }
        if (json->isMember("seed") && !(*json)["seed"].isNull()) {
            const auto& value = (*json)["seed"];
            if (!value.isInt64() || value.asInt64() < 0 || value.asInt64() > service::kMaxSeed) {
                co_return badRequest("'seed' must be an integer from 0 to 2^53-1, or null.");
            }
            request.seed = value.asInt64();
        }
    }

    const auto run = co_await simulations_->runSimulation(*seasonId, request);

    auto response = drogon::HttpResponse::newHttpJsonResponse(runJson(run));
    response->setStatusCode(drogon::k201Created);
    response->addHeader("Location", "/api/v1/seasons/" + id + "/simulations/latest");
    co_return response;
}

// GET /api/v1/seasons/{id}/simulations/latest   (G4)
drogon::Task<drogon::HttpResponsePtr> SimulationController::latest(drogon::HttpRequestPtr /*req*/,
                                                                   std::string id) const {
    const auto seasonId = parsePositiveId(id);
    if (!seasonId) {
        co_return invalidId(id);
    }
    const auto run = co_await simulations_->latest(*seasonId);
    co_return drogon::HttpResponse::newHttpJsonResponse(runJson(run));
}

}  // namespace matchday::api
