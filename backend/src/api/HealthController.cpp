#include "api/HealthController.hpp"

namespace matchday::api {

// NOLINTNEXTLINE(readability-convert-member-functions-to-static): Drogon registers member functions
void HealthController::get(const drogon::HttpRequestPtr& /*req*/,
                           std::function<void(const drogon::HttpResponsePtr&)>&& callback) const {
    Json::Value body;
    body["status"] = "ok";
    body["version"] = MATCHDAY_VERSION;

    callback(drogon::HttpResponse::newHttpJsonResponse(body));
}

}  // namespace matchday::api