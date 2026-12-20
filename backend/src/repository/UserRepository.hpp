#pragma once

#include <drogon/orm/DbClient.h>
#include <drogon/utils/coroutine.h>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "security/Role.hpp"

namespace matchday::repository {

struct NewUser {
    std::string email;
    std::string displayName;
    std::string passwordHash;  // already hashed — the repository never sees a password
    std::vector<security::Role> roles;
};

// Everything a login needs. Only used inside the server, never sent to a client.
struct UserCredentials {
    std::int64_t id = 0;
    std::string email;
    std::string displayName;
    std::string passwordHash;
    std::vector<security::Role> roles;
};

// Public profile: what the user may see about themselves (no password hash)
struct UserProfile {
    std::int64_t id = 0;
    std::string email;
    std::string displayName;
    std::vector<security::Role> roles;

    [[nodiscard]] bool hasRole(security::Role role) const {
        return std::ranges::find(roles, role) != roles.end();
    }
};

class UserRepository {
public:
    explicit UserRepository(drogon::orm::DbClientPtr db);

    // User + roles in ONE transaction. std::nullopt if the email is taken
    // (case-insensitive: "Anna@X.de" and "anna@x.de" are the same user).
    [[nodiscard]] drogon::Task<std::optional<std::int64_t>> create(NewUser user) const;

    // Case-insensitive lookup; std::nullopt if there is no such user
    [[nodiscard]] drogon::Task<std::optional<UserCredentials>> findByEmail(std::string email) const;

    [[nodiscard]] drogon::Task<std::vector<security::Role>> findRoles(std::int64_t userId) const;

    // Idempotent: granting a role the user already has, or revoking one they do not
    // have, changes nothing and is not an error
    [[nodiscard]] drogon::Task<> grantRole(std::int64_t userId, security::Role role) const;
    [[nodiscard]] drogon::Task<> revokeRole(std::int64_t userId, security::Role role) const;

    // Profile with the CURRENT roles; std::nullopt if the user no longer exists
    [[nodiscard]] drogon::Task<std::optional<UserProfile>> findById(std::int64_t userId) const;

private:
    drogon::orm::DbClientPtr db_;
};

}  // namespace matchday::repository
