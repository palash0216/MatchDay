#include "service/AuthService.hpp"

#include <utility>

namespace matchday::service {

AuthService::AuthService(std::shared_ptr<repository::UserRepository> users,
                         std::shared_ptr<const security::PasswordHasher> hasher,
                         std::shared_ptr<const security::TokenService> tokens)
    : users_(std::move(users)), hasher_(std::move(hasher)), tokens_(std::move(tokens)) {}

drogon::Task<std::optional<security::IssuedToken>> AuthService::login(
    Credentials credentials) const {
    const auto user = co_await users_->findByEmail(std::move(credentials.email));
    if (!user || !hasher_->verify(credentials.password, user->passwordHash)) {
        co_return std::nullopt;
    }
    co_return tokens_->issue(user->id, user->roles);
}

}  // namespace matchday::service
