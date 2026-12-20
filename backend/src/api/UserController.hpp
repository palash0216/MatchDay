#pragma once

#include <drogon/HttpController.h>

#include <memory>
#include <string>

#include "service/UserService.hpp"

namespace matchday::api {

class UserController : public drogon::HttpController<UserController, false> {
public:
    explicit UserController(std::shared_ptr<service::UserService> users);

    METHOD_LIST_BEGIN
    ADD_METHOD_TO(UserController::grantRole, "/api/v1/users/{userId}/roles/{role}", drogon::Put,
                  "matchday::api::AdminFilter");
    ADD_METHOD_TO(UserController::revokeRole, "/api/v1/users/{userId}/roles/{role}", drogon::Delete,
                  "matchday::api::AdminFilter");
    METHOD_LIST_END

    // PUT and DELETE are idempotent by definition: repeating them gives the same
    // state, so both answer 204 also when nothing had to change
    drogon::Task<drogon::HttpResponsePtr> grantRole(drogon::HttpRequestPtr req, std::string userId,
                                                    std::string role) const;
    drogon::Task<drogon::HttpResponsePtr> revokeRole(drogon::HttpRequestPtr req, std::string userId,
                                                     std::string role) const;

private:
    std::shared_ptr<service::UserService> users_;
};

}  // namespace matchday::api
