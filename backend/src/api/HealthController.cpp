#include "api/HealthController.hpp"

#include <utility>

#include "app/SchemaCheck.hpp"

namespace matchday::api {

HealthController::HealthController(drogon::orm::DbClientPtr db,
                                   std::shared_ptr<const std::atomic<bool>> draining)
    : db_(std::move(db)), draining_(std::move(draining)) {}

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

    if (draining_->load()) {
        // Checked first: during shutdown the answer must be "no" even if the
        // database is fine, so no new traffic is sent here
        body["status"] = "shutting-down";
        body["reason"] = "shutting down";
        auto response = drogon::HttpResponse::newHttpJsonResponse(body);
        response->setStatusCode(drogon::k503ServiceUnavailable);
        co_return response;
    }

    const auto schema = co_await app::checkSchema(db_);
    body["status"] = schema.ready() ? "ok" : "unavailable";
    body["database"] = schema.databaseUp ? "up" : "down";
    if (schema.databaseUp) {
        body["schema"]["current"] = schema.current;
        body["schema"]["required"] = schema.required;
    }
    if (!schema.ready()) {
        body["reason"] = schema.problem();
    }

    auto response = drogon::HttpResponse::newHttpJsonResponse(body);
    if (!schema.ready()) {
        response->setStatusCode(drogon::k503ServiceUnavailable);
    }
    co_return response;
}

}  // namespace matchday::api
