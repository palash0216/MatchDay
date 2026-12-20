#pragma once

#include <drogon/HttpFilter.h>

#include <memory>
#include <utility>

#include "api/Authenticator.hpp"

namespace matchday::api {

// Filters run BEFORE the controller method. Returning a response stops the request
// there; returning nullptr lets it continue. Attached per route in ADD_METHOD_TO:
//   ADD_METHOD_TO(ClubController::create, "/api/v1/clubs", drogon::Post,
//                 "matchday::api::AdminFilter");
// `false` = not auto-created by Drogon: we create them with their dependencies and
// register them in Application (same idea as the controllers).

// Any logged-in user
class AuthenticatedFilter : public drogon::HttpCoroFilter<AuthenticatedFilter, false> {
public:
    explicit AuthenticatedFilter(std::shared_ptr<const Authenticator> authenticator)
        : authenticator_(std::move(authenticator)) {}

    // Signature fixed by Drogon. A reference parameter in a coroutine can dangle after
    // co_await, so the request pointer is copied BEFORE the first suspension.
    // NOLINTNEXTLINE(cppcoreguidelines-avoid-reference-coroutine-parameters)
    drogon::Task<drogon::HttpResponsePtr> doFilter(const drogon::HttpRequestPtr& req) override {
        // NOLINTNEXTLINE(performance-unnecessary-copy-initialization): the copy IS the fix
        const drogon::HttpRequestPtr request = req;
        co_return (co_await authenticator_->authenticate(request)).rejection;
    }

private:
    std::shared_ptr<const Authenticator> authenticator_;
};

// Logged in AND role ADMIN
class AdminFilter : public drogon::HttpCoroFilter<AdminFilter, false> {
public:
    explicit AdminFilter(std::shared_ptr<const Authenticator> authenticator)
        : authenticator_(std::move(authenticator)) {}

    // See AuthenticatedFilter: copy before the first co_await
    // NOLINTNEXTLINE(cppcoreguidelines-avoid-reference-coroutine-parameters)
    drogon::Task<drogon::HttpResponsePtr> doFilter(const drogon::HttpRequestPtr& req) override {
        // NOLINTNEXTLINE(performance-unnecessary-copy-initialization): the copy IS the fix
        const drogon::HttpRequestPtr request = req;
        co_return (co_await authenticator_->requireRole(request, security::Role::Admin)).rejection;
    }

private:
    std::shared_ptr<const Authenticator> authenticator_;
};

}  // namespace matchday::api
