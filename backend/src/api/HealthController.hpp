#pragma once

#include <drogon/HttpController.h>
#include <drogon/orm/DbClient.h>

#include <atomic>
#include <memory>

namespace matchday::api {

// Created by Application (not by Drogon), because it needs the database client.
//
//   GET /api/v1/health         liveness:  the process runs and answers (no database).
//                              Restart the container only if THIS fails.
//   GET /api/v1/health/ready   readiness: database reachable, schema up to date, not
//                              shutting down. Send traffic only while this is 200.
class HealthController : public drogon::HttpController<HealthController, false> {
public:
    // draining: set when a graceful shutdown starts (readiness then answers 503)
    HealthController(drogon::orm::DbClientPtr db,
                     std::shared_ptr<const std::atomic<bool>> draining);

    METHOD_LIST_BEGIN
    ADD_METHOD_TO(HealthController::live, "/api/v1/health", drogon::Get);
    ADD_METHOD_TO(HealthController::ready, "/api/v1/health/ready", drogon::Get);
    METHOD_LIST_END

    // Liveness: is the process running? (never touches the database)
    drogon::Task<drogon::HttpResponsePtr> live(drogon::HttpRequestPtr req) const;

    // Readiness: can the server do real work right now?
    drogon::Task<drogon::HttpResponsePtr> ready(drogon::HttpRequestPtr req) const;

private:
    drogon::orm::DbClientPtr db_;
    std::shared_ptr<const std::atomic<bool>> draining_;
};

}  // namespace matchday::api
