#pragma once

#include <drogon/HttpResponse.h>

#include <string>

namespace matchday::api {

// RFC 9457 Problem Details, the error format from docs/api/openapi.yaml.
// A struct + designated initializers ({.title = ...}) instead of four parameters:
// three strings in a row are easy to pass in the wrong order.
struct Problem {
    drogon::HttpStatusCode status = drogon::k500InternalServerError;
    std::string type;
    std::string title;
    std::string detail;
};

inline drogon::HttpResponsePtr makeProblem(const Problem& problem) {
    Json::Value body;
    body["type"] = "https://matchday.dev/errors/" + problem.type;
    body["title"] = problem.title;
    body["status"] = static_cast<int>(problem.status);
    body["detail"] = problem.detail;

    auto response = drogon::HttpResponse::newHttpJsonResponse(body);
    response->setStatusCode(problem.status);
    response->setContentTypeString("application/problem+json");
    return response;
}

}  // namespace matchday::api
