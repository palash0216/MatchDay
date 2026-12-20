#pragma once

#include <drogon/HttpController.h>

#include <memory>
#include <string>

#include "service/SimulationService.hpp"

namespace matchday::api {

class SimulationController : public drogon::HttpController<SimulationController, false> {
public:
    explicit SimulationController(std::shared_ptr<service::SimulationService> simulations);

    METHOD_LIST_BEGIN
    ADD_METHOD_TO(SimulationController::start, "/api/v1/seasons/{id}/simulations", drogon::Post,
                  "matchday::api::AdminFilter");
    ADD_METHOD_TO(SimulationController::latest, "/api/v1/seasons/{id}/simulations/latest",
                  drogon::Get);
    METHOD_LIST_END

    drogon::Task<drogon::HttpResponsePtr> start(drogon::HttpRequestPtr req, std::string id) const;
    drogon::Task<drogon::HttpResponsePtr> latest(drogon::HttpRequestPtr req, std::string id) const;

private:
    std::shared_ptr<service::SimulationService> simulations_;
};

}  // namespace matchday::api
