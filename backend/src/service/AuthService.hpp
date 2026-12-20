#pragma once

#include <drogon/utils/coroutine.h>

#include <memory>
#include <optional>
#include <string>

#include "repository/UserRepository.hpp"
#include "security/PasswordHasher.hpp"
#include "security/TokenService.hpp"

namespace matchday::service {

// Named fields: login("secret", "anna@x.de") cannot happen by accident
struct Credentials {
    std::string email;
    std::string password;
};

class AuthService {
public:
    AuthService(std::shared_ptr<repository::UserRepository> users,
                std::shared_ptr<const security::PasswordHasher> hasher,
                std::shared_ptr<const security::TokenService> tokens);

    // A token if email + password match, otherwise std::nullopt.
    // Deliberately ONE answer for "no such user" and "wrong password", so the
    // response does not reveal which emails have an account.
    [[nodiscard]] drogon::Task<std::optional<security::IssuedToken>> login(
        Credentials credentials) const;

private:
    std::shared_ptr<repository::UserRepository> users_;
    std::shared_ptr<const security::PasswordHasher> hasher_;
    std::shared_ptr<const security::TokenService> tokens_;
};

}  // namespace matchday::service
