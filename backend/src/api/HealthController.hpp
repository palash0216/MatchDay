#pragma once

#include <drogon/HttpController.h>
#include <drogon/orm/DbClient.h>

namespace matchday::api {

// Created in main.cpp (not by Drogon), because it needs the database client.
class HealthController : public drogon::HttpController<HealthController, false> {
public:
    explicit HealthController(drogon::orm::DbClientPtr db);

    METHOD_LIST_BEGIN
    ADD_METHOD_TO(HealthController::live, "/api/v1/health", drogon::Get);
    ADD_METHOD_TO(HealthController::ready, "/api/v1/health/ready", drogon::Get);
    METHOD_LIST_END

    // Liveness: is the process running? (never touches the database)
    drogon::Task<drogon::HttpResponsePtr> live(drogon::HttpRequestPtr req) const;

    // Readiness: can the server do real work right now? (checks the database)
    drogon::Task<drogon::HttpResponsePtr> ready(drogon::HttpRequestPtr req) const;

private:
    drogon::orm::DbClientPtr db_;
};

}  // namespace matchday::api
