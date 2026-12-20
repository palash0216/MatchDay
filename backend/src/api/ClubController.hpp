#pragma once

#include <drogon/HttpController.h>

#include <memory>
#include <string>

#include "repository/ClubRepository.hpp"

namespace matchday::api {

// `false` = Drogon must NOT create this controller itself.
// We create it in main.cpp and hand it its repository (dependency injection).
class ClubController : public drogon::HttpController<ClubController, false> {
public:
    explicit ClubController(std::shared_ptr<repository::ClubRepository> clubs);

    METHOD_LIST_BEGIN
    ADD_METHOD_TO(ClubController::list, "/api/v1/clubs", drogon::Get);
    ADD_METHOD_TO(ClubController::get, "/api/v1/clubs/{id}", drogon::Get);
    ADD_METHOD_TO(ClubController::create, "/api/v1/clubs", drogon::Post,
                  "matchday::api::AdminFilter");
    METHOD_LIST_END

    // Coroutine handlers: parameters by value, the response is co_returned.
    drogon::Task<drogon::HttpResponsePtr> list(drogon::HttpRequestPtr req) const;
    drogon::Task<drogon::HttpResponsePtr> get(drogon::HttpRequestPtr req, std::string id) const;
    drogon::Task<drogon::HttpResponsePtr> create(drogon::HttpRequestPtr req) const;

private:
    std::shared_ptr<repository::ClubRepository> clubs_;
};

}  // namespace matchday::api
