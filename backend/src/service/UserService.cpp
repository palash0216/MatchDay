#include "service/UserService.hpp"

#include <drogon/drogon.h>

#include <string>
#include <utility>

#include "service/ServiceErrors.hpp"

namespace matchday::service {

UserService::UserService(std::shared_ptr<repository::UserRepository> users)
    : users_(std::move(users)) {}

drogon::Task<> UserService::requireUser(std::int64_t userId) const {
    if (!co_await users_->findById(userId)) {
        throw NotFoundError("User " + std::to_string(userId) + " does not exist.");
    }
}

drogon::Task<> UserService::grantRole(repository::UserProfile actor, std::int64_t userId,
                                      security::Role role) const {
    // `actor` is taken BY VALUE: a reference parameter could dangle after co_await
    const auto actorId = actor.id;
    co_await requireUser(userId);
    co_await users_->grantRole(userId, role);
    // Who did what: the start of an audit trail (STRIDE "repudiation")
    LOG_INFO << "Audit: user " << actorId << " granted " << security::toString(role) << " to user "
             << userId;
}

drogon::Task<> UserService::revokeRole(repository::UserProfile actor, std::int64_t userId,
                                       security::Role role) const {
    const auto actorId = actor.id;
    if (actorId == userId && role == security::Role::Admin) {
        throw ConflictError(
            "You cannot remove your own ADMIN role. Ask another administrator to do it.");
    }
    co_await requireUser(userId);
    co_await users_->revokeRole(userId, role);
    LOG_INFO << "Audit: user " << actorId << " revoked " << security::toString(role)
             << " from user " << userId;
}

}  // namespace matchday::service
