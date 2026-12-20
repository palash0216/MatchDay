#pragma once

#include <drogon/HttpController.h>

#include <memory>

#include "service/AuthService.hpp"

namespace matchday::api {

class AuthController : public drogon::HttpController<AuthController, false> {
public:
    explicit AuthController(std::shared_ptr<service::AuthService> auth);

    METHOD_LIST_BEGIN
    ADD_METHOD_TO(AuthController::login, "/api/v1/auth/login", drogon::Post);
    METHOD_LIST_END

    drogon::Task<drogon::HttpResponsePtr> login(drogon::HttpRequestPtr req) const;

private:
    std::shared_ptr<service::AuthService> auth_;
};

}  // namespace matchday::api
