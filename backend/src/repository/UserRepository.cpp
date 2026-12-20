#include "repository/UserRepository.hpp"

#include <string>
#include <utility>

#include "repository/TransactionCommit.hpp"

namespace matchday::repository {

UserRepository::UserRepository(drogon::orm::DbClientPtr db) : db_(std::move(db)) {}

drogon::Task<std::optional<std::int64_t>> UserRepository::create(NewUser user) const {
    auto transaction = co_await db_->newTransactionCoro();

    // The unique index is on lower(email) -> the conflict target is that expression
    const auto inserted = co_await transaction->execSqlCoro(
        "INSERT INTO app_user (email, display_name, password_hash) VALUES ($1, $2, $3) "
        "ON CONFLICT ((lower(email))) DO NOTHING RETURNING id",
        user.email, user.displayName, user.passwordHash);
    if (inserted.empty()) {
        co_return std::nullopt;  // nothing written; the transaction just ends
    }
    const auto userId = inserted[0]["id"].as<std::int64_t>();

    for (const auto role : user.roles) {
        co_await transaction->execSqlCoro(
            "INSERT INTO user_role (user_id, role) VALUES ($1, $2) ON CONFLICT DO NOTHING", userId,
            std::string(security::toString(role)));
    }
    co_await commit(std::move(transaction));
    co_return userId;
}

drogon::Task<std::optional<UserCredentials>> UserRepository::findByEmail(std::string email) const {
    const auto rows = co_await db_->execSqlCoro(
        "SELECT id, email, display_name, password_hash FROM app_user "
        "WHERE lower(email) = lower($1)",
        email);
    if (rows.empty()) {
        co_return std::nullopt;
    }
    UserCredentials user{.id = rows[0]["id"].as<std::int64_t>(),
                         .email = rows[0]["email"].as<std::string>(),
                         .displayName = rows[0]["display_name"].as<std::string>(),
                         .passwordHash = rows[0]["password_hash"].as<std::string>(),
                         .roles = {}};
    user.roles = co_await findRoles(user.id);
    co_return user;
}

drogon::Task<std::vector<security::Role>> UserRepository::findRoles(std::int64_t userId) const {
    const auto rows = co_await db_->execSqlCoro(
        "SELECT role FROM user_role WHERE user_id = $1 ORDER BY role", userId);
    std::vector<security::Role> roles;
    roles.reserve(rows.size());
    for (const auto& row : rows) {
        if (const auto role = security::parseRole(row["role"].as<std::string>())) {
            roles.push_back(*role);
        }
    }
    co_return roles;
}

}  // namespace matchday::repository

namespace matchday::repository {

drogon::Task<std::optional<UserProfile>> UserRepository::findById(std::int64_t userId) const {
    const auto rows = co_await db_->execSqlCoro(
        "SELECT id, email, display_name FROM app_user WHERE id = $1", userId);
    if (rows.empty()) {
        co_return std::nullopt;
    }
    UserProfile profile{.id = rows[0]["id"].as<std::int64_t>(),
                        .email = rows[0]["email"].as<std::string>(),
                        .displayName = rows[0]["display_name"].as<std::string>(),
                        .roles = {}};
    profile.roles = co_await findRoles(profile.id);
    co_return profile;
}

drogon::Task<> UserRepository::grantRole(std::int64_t userId, security::Role role) const {
    co_await db_->execSqlCoro(
        "INSERT INTO user_role (user_id, role) VALUES ($1, $2) ON CONFLICT DO NOTHING", userId,
        std::string(security::toString(role)));
}

drogon::Task<> UserRepository::revokeRole(std::int64_t userId, security::Role role) const {
    co_await db_->execSqlCoro("DELETE FROM user_role WHERE user_id = $1 AND role = $2", userId,
                              std::string(security::toString(role)));
}

}  // namespace matchday::repository
