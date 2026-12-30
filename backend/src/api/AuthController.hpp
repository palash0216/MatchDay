#pragma once

#include <drogon/HttpController.h>

#include <memory>

#include "security/ClientIp.hpp"
#include "service/AuthService.hpp"

namespace matchday::api {

class AuthController : public drogon::HttpController<AuthController, false> {
public:
    // trustedProxies: whose X-Forwarded-For names the client (rate limiting is per client IP)
    AuthController(std::shared_ptr<service::AuthService> auth,
                   security::TrustedProxies trustedProxies);

    METHOD_LIST_BEGIN
    ADD_METHOD_TO(AuthController::login, "/api/v1/auth/login", drogon::Post);
    METHOD_LIST_END

    drogon::Task<drogon::HttpResponsePtr> login(drogon::HttpRequestPtr req) const;

private:
    std::shared_ptr<service::AuthService> auth_;
    security::TrustedProxies trustedProxies_;
};

}  // namespace matchday::api
