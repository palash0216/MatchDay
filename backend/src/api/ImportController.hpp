#pragma once

#include <drogon/HttpController.h>

#include <memory>
#include <string>

#include "service/ImportService.hpp"

namespace matchday::api {

// Imports from OpenLigaDB, for admins only:
//   POST /api/v1/imports        {"league": "bl1", "season": 2024, "dryRun": false}
//                               -> 202 Accepted + Location: /api/v1/imports/{id}
//   GET  /api/v1/imports/{id}   status, counts, error, first 100 issues (poll this)
//   GET  /api/v1/imports        the 20 most recent runs
class ImportController : public drogon::HttpController<ImportController, false> {
public:
    explicit ImportController(std::shared_ptr<service::ImportService> imports);

    METHOD_LIST_BEGIN
    ADD_METHOD_TO(ImportController::start, "/api/v1/imports", drogon::Post,
                  "matchday::api::AdminFilter");
    ADD_METHOD_TO(ImportController::list, "/api/v1/imports", drogon::Get,
                  "matchday::api::AdminFilter");
    ADD_METHOD_TO(ImportController::find, "/api/v1/imports/{id}", drogon::Get,
                  "matchday::api::AdminFilter");
    METHOD_LIST_END

    drogon::Task<drogon::HttpResponsePtr> start(drogon::HttpRequestPtr req) const;
    drogon::Task<drogon::HttpResponsePtr> list(drogon::HttpRequestPtr req) const;
    drogon::Task<drogon::HttpResponsePtr> find(drogon::HttpRequestPtr req, std::string id) const;

private:
    std::shared_ptr<service::ImportService> imports_;
};

}  // namespace matchday::api
