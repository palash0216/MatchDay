#include "api/UserController.hpp"

#include <optional>
#include <utility>

#include "api/Authenticator.hpp"
#include "api/Problem.hpp"
#include "api/RequestParsing.hpp"
#include "security/Role.hpp"

namespace matchday::api {

namespace {

struct RoleChange {
    std::int64_t userId = 0;
    security::Role role = security::Role::Player;
};

// Validates both path parameters; a response means "stop, send this"
std::optional<drogon::HttpResponsePtr> parse(const std::string& userId, const std::string& role,
                                             RoleChange& out) {
    const auto id = parsePositiveId(userId);
    if (!id) {
        return makeProblem({.status = drogon::k400BadRequest,
                            .type = "invalid-id",
                            .title = "Invalid id",
                            .detail = "'" + userId + "' is not a valid user id."});
    }
    const auto parsed = security::parseRole(role);
    if (!parsed) {
        return makeProblem(
            {.status = drogon::k400BadRequest,
             .type = "invalid-role",
             .title = "Invalid role",
             .detail = "'" + role + "' is not a role. Use ADMIN, COACH, PLAYER or REFEREE."});
    }
    out = {.userId = *id, .role = *parsed};
    return std::nullopt;
}

drogon::HttpResponsePtr noContent() {
    auto response = drogon::HttpResponse::newHttpResponse();
    response->setStatusCode(drogon::k204NoContent);
    return response;
}

}  // namespace

UserController::UserController(std::shared_ptr<service::UserService> users)
    : users_(std::move(users)) {}

// PUT /api/v1/users/{userId}/roles/{role}
drogon::Task<drogon::HttpResponsePtr> UserController::grantRole(drogon::HttpRequestPtr req,
                                                                std::string userId,
                                                                std::string role) const {
    RoleChange change;
    if (auto error = parse(userId, role, change)) {
        co_return *error;
    }
    co_await users_->grantRole(currentUser(req), change.userId, change.role);
    co_return noContent();
}

// DELETE /api/v1/users/{userId}/roles/{role}
drogon::Task<drogon::HttpResponsePtr> UserController::revokeRole(drogon::HttpRequestPtr req,
                                                                 std::string userId,
                                                                 std::string role) const {
    RoleChange change;
    if (auto error = parse(userId, role, change)) {
        co_return *error;
    }
    co_await users_->revokeRole(currentUser(req), change.userId, change.role);
    co_return noContent();
}

}  // namespace matchday::api
