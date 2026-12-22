#pragma once

#include <drogon/HttpController.h>

#include <memory>
#include <string>

#include "service/SeasonService.hpp"

namespace matchday::api {

class SeasonController : public drogon::HttpController<SeasonController, false> {
public:
    explicit SeasonController(std::shared_ptr<service::SeasonService> seasons);

    METHOD_LIST_BEGIN
    ADD_METHOD_TO(SeasonController::list, "/api/v1/seasons", drogon::Get);
    ADD_METHOD_TO(SeasonController::find, "/api/v1/seasons/{id}", drogon::Get);
    ADD_METHOD_TO(SeasonController::generateFixtures, "/api/v1/seasons/{id}/fixtures", drogon::Post,
                  "matchday::api::AdminFilter");
    ADD_METHOD_TO(SeasonController::standings, "/api/v1/seasons/{id}/standings", drogon::Get);
    ADD_METHOD_TO(SeasonController::matches, "/api/v1/seasons/{id}/matches", drogon::Get);
    ADD_METHOD_TO(SeasonController::topScorers, "/api/v1/seasons/{id}/top-scorers", drogon::Get);
    METHOD_LIST_END

    drogon::Task<drogon::HttpResponsePtr> list(drogon::HttpRequestPtr req) const;
    drogon::Task<drogon::HttpResponsePtr> find(drogon::HttpRequestPtr req, std::string id) const;
    drogon::Task<drogon::HttpResponsePtr> generateFixtures(drogon::HttpRequestPtr req,
                                                           std::string id) const;
    drogon::Task<drogon::HttpResponsePtr> standings(drogon::HttpRequestPtr req,
                                                    std::string id) const;
    drogon::Task<drogon::HttpResponsePtr> matches(drogon::HttpRequestPtr req, std::string id) const;
    drogon::Task<drogon::HttpResponsePtr> topScorers(drogon::HttpRequestPtr req,
                                                     std::string id) const;

private:
    std::shared_ptr<service::SeasonService> seasons_;
};

}  // namespace matchday::api
