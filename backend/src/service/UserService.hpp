#pragma once

#include <drogon/utils/coroutine.h>

#include <cstdint>
#include <memory>

#include "repository/UserRepository.hpp"
#include "security/Role.hpp"

namespace matchday::service {

// Role management by administrators (issue #65)
class UserService {
public:
    explicit UserService(std::shared_ptr<repository::UserRepository> users);

    // Throws NotFoundError if the user does not exist
    [[nodiscard]] drogon::Task<> grantRole(repository::UserProfile actor, std::int64_t userId,
                                           security::Role role) const;

    // Throws NotFoundError if the user does not exist, ConflictError if an admin
    // tries to remove their OWN admin role (they could lock everyone out)
    [[nodiscard]] drogon::Task<> revokeRole(repository::UserProfile actor, std::int64_t userId,
                                            security::Role role) const;

private:
    drogon::Task<> requireUser(std::int64_t userId) const;

    std::shared_ptr<repository::UserRepository> users_;
};

}  // namespace matchday::service
