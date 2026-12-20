#pragma once

#include <drogon/HttpController.h>

namespace matchday::api {

// GET /api/v1/me — who am I? (any logged-in user)
class MeController : public drogon::HttpController<MeController, false> {
public:
    METHOD_LIST_BEGIN
    ADD_METHOD_TO(MeController::me, "/api/v1/me", drogon::Get,
                  "matchday::api::AuthenticatedFilter");
    METHOD_LIST_END

    drogon::Task<drogon::HttpResponsePtr> me(drogon::HttpRequestPtr req) const;
};

}  // namespace matchday::api
