#include "api/ImportController.hpp"

#include <optional>
#include <utility>

#include "api/Authenticator.hpp"
#include "api/Problem.hpp"
#include "api/RequestParsing.hpp"
#include "importer/OpenLigaDbParser.hpp"

namespace matchday::api {

namespace {

Json::Value toJson(const importer::ImportRunRecord& run) {
    Json::Value json;
    json["id"] = static_cast<Json::Int64>(run.id);
    json["source"] = run.source;
    json["league"] = run.leagueShortcut;
    json["season"] = run.seasonYear;
    json["dryRun"] = run.dryRun;
    json["status"] = run.status;
    json["startedBy"] = run.startedByUserId
                            ? Json::Value(static_cast<Json::Int64>(*run.startedByUserId))
                            : Json::Value();
    json["startedAt"] = run.startedAt;
    json["finishedAt"] = run.finishedAt ? Json::Value(*run.finishedAt) : Json::Value();
    json["counts"]["created"] = run.created;
    json["counts"]["updated"] = run.updated;
    json["counts"]["unchanged"] = run.unchanged;
    json["counts"]["skipped"] = run.skipped;
    json["error"] = run.error ? Json::Value(*run.error) : Json::Value();
    return json;
}

drogon::HttpResponsePtr invalid(const std::string& detail) {
    return makeProblem({.status = drogon::k400BadRequest,
                        .type = "invalid-request",
                        .title = "Invalid request",
                        .detail = detail});
}

// {"league": "bl1", "season": 2024, "dryRun": false}; a response means "stop, send this"
std::optional<drogon::HttpResponsePtr> parse(const drogon::HttpRequestPtr& req,
                                             importer::ImportRequest& out) {
    const auto json = req->getJsonObject();
    if (!json || !json->isObject()) {
        return invalid(R"(Body must be a JSON object: {"league": "bl1", "season": 2024}.)");
    }
    const auto& league = (*json)["league"];
    if (!league.isString() ||
        !importer::OpenLigaDbParser::isValidLeagueShortcut(league.asString())) {
        return invalid(
            "'league' must be an OpenLigaDB league shortcut: 1-20 lowercase letters or digits, "
            "e.g. \"bl1\".");
    }
    const auto& season = (*json)["season"];
    if (!season.isInt() || !importer::OpenLigaDbParser::isValidSeasonYear(season.asInt())) {
        return invalid(
            "'season' must be the year the season starts, 1963-2100 (2024 = season 2024/25).");
    }
    const auto& dryRun = (*json)["dryRun"];
    if (!dryRun.isNull() && !dryRun.isBool()) {
        return invalid("'dryRun' must be true or false.");
    }
    out.leagueShortcut = league.asString();
    out.seasonYear = season.asInt();
    out.dryRun = dryRun.isBool() && dryRun.asBool();
    out.startedByUserId = currentUser(req).id;
    return std::nullopt;
}

}  // namespace

ImportController::ImportController(std::shared_ptr<service::ImportService> imports)
    : imports_(std::move(imports)) {}

// POST /api/v1/imports
drogon::Task<drogon::HttpResponsePtr> ImportController::start(drogon::HttpRequestPtr req) const {
    importer::ImportRequest request;
    if (auto error = parse(req, request)) {
        co_return *error;
    }
    std::optional<importer::ImportRunRecord> run;
    try {
        run = co_await imports_->start(request);
    } catch (const importer::ImportAlreadyRunning&) {
        run.reset();
    } catch (const service::ImportQueueFull&) {
        auto response = makeProblem(
            {.status = drogon::k429TooManyRequests,
             .type = "import-queue-full",
             .title = "Too many imports",
             .detail = "Up to 3 imports can run or wait at the same time. Try again later."});
        response->addHeader("Retry-After", "60");
        co_return response;
    } catch (const service::ImportsStopped&) {
        co_return makeProblem({.status = drogon::k503ServiceUnavailable,
                               .type = "shutting-down",
                               .title = "Shutting down",
                               .detail = "The server is shutting down. Try again in a moment."});
    }
    if (!run) {
        co_return makeProblem(
            {.status = drogon::k409Conflict,
             .type = "import-already-running",
             .title = "Import already running",
             .detail = "An import of " + request.leagueShortcut + " " +
                       std::to_string(request.seasonYear) +
                       " is running. Wait for it to finish (see GET /api/v1/imports)."});
    }
    // 202 Accepted: "I took the job, it is not done yet". Location says where to poll.
    auto response = drogon::HttpResponse::newHttpJsonResponse(toJson(*run));
    response->setStatusCode(drogon::k202Accepted);
    response->addHeader("Location", "/api/v1/imports/" + std::to_string(run->id));
    co_return response;
}

// GET /api/v1/imports
drogon::Task<drogon::HttpResponsePtr> ImportController::list(drogon::HttpRequestPtr /*req*/) const {
    Json::Value body(Json::arrayValue);
    for (const auto& run : co_await imports_->recent()) {
        body.append(toJson(run));
    }
    co_return drogon::HttpResponse::newHttpJsonResponse(body);
}

// GET /api/v1/imports/{id}
drogon::Task<drogon::HttpResponsePtr> ImportController::find(drogon::HttpRequestPtr /*req*/,
                                                             std::string id) const {
    const auto runId = parsePositiveId(id);
    if (!runId) {
        co_return makeProblem({.status = drogon::k400BadRequest,
                               .type = "invalid-id",
                               .title = "Invalid id",
                               .detail = "'" + id + "' is not a valid import id."});
    }
    const auto details = co_await imports_->find(*runId);
    if (!details) {
        co_return makeProblem(
            {.status = drogon::k404NotFound,
             .type = "import-not-found",
             .title = "Import not found",
             .detail = "There is no import with id " + std::to_string(*runId) + "."});
    }
    auto body = toJson(details->run);
    body["issues"] = Json::Value(Json::arrayValue);
    for (const auto& issue : details->issues) {
        Json::Value entry;
        entry["externalId"] =
            issue.externalId.empty() ? Json::Value() : Json::Value(issue.externalId);
        entry["reason"] = issue.reason;
        body["issues"].append(entry);
    }
    co_return drogon::HttpResponse::newHttpJsonResponse(body);
}

}  // namespace matchday::api
