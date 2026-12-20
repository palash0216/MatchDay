#include "api/MeController.hpp"

#include "api/Authenticator.hpp"

namespace matchday::api {

// Drogon routes to member functions, so this cannot be static
// NOLINTNEXTLINE(readability-convert-member-functions-to-static)
drogon::Task<drogon::HttpResponsePtr> MeController::me(drogon::HttpRequestPtr req) const {
    // The filter already loaded the user (with current roles) — no second query
    const auto& user = currentUser(req);
    Json::Value body;
    body["id"] = static_cast<Json::Int64>(user.id);
    body["email"] = user.email;
    body["displayName"] = user.displayName;
    body["roles"] = Json::Value(Json::arrayValue);
    for (const auto role : user.roles) {
        body["roles"].append(std::string(security::toString(role)));
    }
    auto response = drogon::HttpResponse::newHttpJsonResponse(body);
    response->addHeader("Cache-Control", "no-store");  // personal data
    co_return response;
}

}  // namespace matchday::api
