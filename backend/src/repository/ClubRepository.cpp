#include "repository/ClubRepository.hpp"

#include <utility>

namespace matchday::repository {

namespace {

domain::Club toClub(const drogon::orm::Row& row) {
    domain::Club club;
    club.id = row["id"].as<std::int64_t>();
    club.name = row["name"].as<std::string>();
    if (!row["city"].isNull()) {
        club.city = row["city"].as<std::string>();
    }
    return club;
}

}  // namespace

ClubRepository::ClubRepository(drogon::orm::DbClientPtr db) : db_(std::move(db)) {}

drogon::Task<std::vector<domain::Club>> ClubRepository::findAll() const {
    const auto result = co_await db_->execSqlCoro("SELECT id, name, city FROM club ORDER BY name");

    std::vector<domain::Club> clubs;
    clubs.reserve(result.size());
    for (const auto& row : result) {
        clubs.push_back(toClub(row));
    }
    co_return clubs;
}

drogon::Task<std::optional<domain::Club>> ClubRepository::findById(std::int64_t id) const {
    const auto result =
        co_await db_->execSqlCoro("SELECT id, name, city FROM club WHERE id = $1", id);
    if (result.empty()) {
        co_return std::nullopt;
    }
    co_return toClub(result[0]);
}

drogon::Task<std::optional<domain::Club>> ClubRepository::create(
    std::string name, std::optional<std::string> city) const {
    // ON CONFLICT DO NOTHING: on a duplicate name, insert nothing and return no row,
    // instead of raising an error. Atomic, so no race between "check" and "insert".
    const auto result = co_await db_->execSqlCoro(
        "INSERT INTO club (name, city) VALUES ($1, $2) "
        "ON CONFLICT (name) DO NOTHING "
        "RETURNING id, name, city",
        name, city);
    if (result.empty()) {
        co_return std::nullopt;
    }
    co_return toClub(result[0]);
}

}  // namespace matchday::repository
