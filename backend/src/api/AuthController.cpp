#include "api/AuthController.hpp"

#include <string>
#include <utility>
#include <variant>

#include "api/Problem.hpp"

namespace matchday::api {

AuthController::AuthController(std::shared_ptr<service::AuthService> auth,
                               security::TrustedProxies trustedProxies)
    : auth_(std::move(auth)), trustedProxies_(std::move(trustedProxies)) {}

// POST /api/v1/auth/login   {"email": "...", "password": "..."}
drogon::Task<drogon::HttpResponsePtr> AuthController::login(drogon::HttpRequestPtr req) const {
    const auto json = req->getJsonObject();
    if (!json || !(*json)["email"].isString() || !(*json)["password"].isString() ||
        (*json)["email"].asString().empty() || (*json)["password"].asString().empty()) {
        co_return makeProblem({.status = drogon::k400BadRequest,
                               .type = "invalid-request",
                               .title = "Invalid request",
                               .detail = "Body must be JSON with string fields 'email' and "
                                         "'password'."});
    }

    // Behind the reverse proxy the peer is always the proxy: without this, one client's
    // failed logins would block everyone (the per-IP limit would be one global limit)
    const auto clientIp = security::resolveClientIp(
        req->peerAddr().toIp(), req->getHeader("x-forwarded-for"), trustedProxies_);
    const auto result = co_await auth_->login({.email = (*json)["email"].asString(),
                                               .password = (*json)["password"].asString(),
                                               .clientIp = clientIp});

    if (const auto* limited = std::get_if<service::TooManyAttempts>(&result)) {
        auto response = makeProblem({.status = drogon::k429TooManyRequests,
                                     .type = "too-many-attempts",
                                     .title = "Too many login attempts",
                                     .detail = "Too many failed logins. Try again later."});
        // RFC 9110: seconds until a retry makes sense
        response->addHeader("Retry-After", std::to_string(limited->retryAfter.count()));
        co_return response;
    }
    const auto* token = std::get_if<security::IssuedToken>(&result);
    if (token == nullptr) {
        // Same message for unknown email and wrong password (no user enumeration)
        co_return makeProblem({.status = drogon::k401Unauthorized,
                               .type = "invalid-credentials",
                               .title = "Invalid credentials",
                               .detail = "Email or password is wrong."});
    }

    Json::Value body;
    body["accessToken"] = token->token;
    body["tokenType"] = "Bearer";
    body["expiresIn"] = static_cast<Json::Int64>(token->expiresIn.count());
    auto response = drogon::HttpResponse::newHttpJsonResponse(body);
    // A token is a credential: no browser or proxy may store it (RFC 6749 §5.1)
    response->addHeader("Cache-Control", "no-store");
    co_return response;
}

}  // namespace matchday::api
