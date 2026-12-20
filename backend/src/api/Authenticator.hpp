#pragma once

#include <drogon/HttpRequest.h>
#include <drogon/HttpResponse.h>
#include <drogon/utils/coroutine.h>

#include <memory>
#include <optional>

#include "repository/UserRepository.hpp"
#include "security/Role.hpp"
#include "security/TokenService.hpp"

namespace matchday::api {

// Result of checking a request: either the user, or the response to send instead
struct AuthResult {
    std::optional<repository::UserProfile> user;
    drogon::HttpResponsePtr rejection;  // set when user is empty
};

// Turns "Authorization: Bearer <token>" into a user — or into a 401 / 403.
//
//   no header / not "Bearer …"        -> 401  WWW-Authenticate: Bearer realm="matchday"
//   invalid, expired, forged token     -> 401  … error="invalid_token"
//   valid token, user deleted since    -> 401  … error="invalid_token"
//   valid token, required role missing -> 403  (authenticated, but not allowed)
//
// The roles in the token are NOT trusted for authorization: they are re-read from
// the database on every protected request, so removing a role works immediately
// instead of after the token expires (up to an hour).
class Authenticator {
public:
    Authenticator(std::shared_ptr<const security::TokenService> tokens,
                  std::shared_ptr<repository::UserRepository> users);

    [[nodiscard]] drogon::Task<AuthResult> authenticate(drogon::HttpRequestPtr req) const;

    // authenticate() + role check
    [[nodiscard]] drogon::Task<AuthResult> requireRole(drogon::HttpRequestPtr req,
                                                       security::Role role) const;

private:
    std::shared_ptr<const security::TokenService> tokens_;
    std::shared_ptr<repository::UserRepository> users_;
};

// The user a filter stored in the request (only valid behind an auth filter)
[[nodiscard]] const repository::UserProfile& currentUser(const drogon::HttpRequestPtr& req);

}  // namespace matchday::api
