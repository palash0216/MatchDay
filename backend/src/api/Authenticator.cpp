#include "api/Authenticator.hpp"

#include <string>
#include <string_view>
#include <utility>

#include "api/Problem.hpp"

namespace matchday::api {

namespace {

constexpr const char* kCurrentUserKey = "matchday.currentUser";

drogon::HttpResponsePtr unauthorized(bool tokenWasSent) {
    auto response =
        makeProblem({.status = drogon::k401Unauthorized,
                     .type = "unauthorized",
                     .title = "Authentication required",
                     .detail = tokenWasSent ? "The access token is invalid or has expired."
                                            : "Send a valid access token: Authorization: "
                                              "Bearer <token>."});
    // RFC 6750: tells the client HOW to authenticate (and why it failed)
    response->addHeader("WWW-Authenticate",
                        tokenWasSent ? R"(Bearer realm="matchday", error="invalid_token")"
                                     : R"(Bearer realm="matchday")");
    return response;
}

}  // namespace

Authenticator::Authenticator(std::shared_ptr<const security::TokenService> tokens,
                             std::shared_ptr<repository::UserRepository> users)
    : tokens_(std::move(tokens)), users_(std::move(users)) {}

drogon::Task<AuthResult> Authenticator::authenticate(drogon::HttpRequestPtr req) const {
    constexpr std::string_view kScheme = "Bearer ";
    const std::string& header = req->getHeader("authorization");
    if (!header.starts_with(kScheme) || header.size() == kScheme.size()) {
        co_return AuthResult{.user = std::nullopt, .rejection = unauthorized(false)};
    }

    const auto claims = tokens_->verify(std::string_view(header).substr(kScheme.size()));
    if (!claims) {
        co_return AuthResult{.user = std::nullopt, .rejection = unauthorized(true)};
    }

    // Fresh from the database: deleted users and removed roles take effect now
    auto user = co_await users_->findById(claims->userId);
    if (!user) {
        co_return AuthResult{.user = std::nullopt, .rejection = unauthorized(true)};
    }
    req->attributes()->insert(kCurrentUserKey, *user);
    co_return AuthResult{.user = std::move(user), .rejection = nullptr};
}

drogon::Task<AuthResult> Authenticator::requireRole(drogon::HttpRequestPtr req,
                                                    security::Role role) const {
    auto result = co_await authenticate(req);
    if (result.user && !result.user->hasRole(role)) {
        co_return AuthResult{
            .user = std::nullopt,
            .rejection = makeProblem({.status = drogon::k403Forbidden,
                                      .type = "forbidden",
                                      .title = "Not allowed",
                                      .detail = "This action requires the role " +
                                                std::string(security::toString(role)) + "."})};
    }
    co_return result;
}

const repository::UserProfile& currentUser(const drogon::HttpRequestPtr& req) {
    return req->attributes()->get<repository::UserProfile>(kCurrentUserKey);
}

}  // namespace matchday::api
