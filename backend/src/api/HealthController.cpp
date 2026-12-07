#include "api/HealthController.hpp"

#include <drogon/orm/Exception.h>

#include <utility>

namespace matchday::api {

HealthController::HealthController(drogon::orm::DbClientPtr db) : db_(std::move(db)) {}

// NOLINTNEXTLINE(readability-convert-member-functions-to-static): Drogon registers member functions
drogon::Task<drogon::HttpResponsePtr> HealthController::live(drogon::HttpRequestPtr /*req*/) const {
    Json::Value body;
    body["status"] = "ok";
    body["version"] = MATCHDAY_VERSION;
    co_return drogon::HttpResponse::newHttpJsonResponse(body);
}

drogon::Task<drogon::HttpResponsePtr> HealthController::ready(
    drogon::HttpRequestPtr /*req*/) const {
    Json::Value body;
    body["version"] = MATCHDAY_VERSION;

    bool databaseUp = true;
    try {
        co_await db_->execSqlCoro("SELECT 1");
    } catch (const drogon::orm::DrogonDbException& e) {
        LOG_WARN << "Readiness check failed: " << e.base().what();
        databaseUp = false;
    }

    body["status"] = databaseUp ? "ok" : "unavailable";
    body["database"] = databaseUp ? "up" : "down";

    auto response = drogon::HttpResponse::newHttpJsonResponse(body);
    if (!databaseUp) {
        response->setStatusCode(drogon::k503ServiceUnavailable);
    }
    co_return response;
}

}  // namespace matchday::api
