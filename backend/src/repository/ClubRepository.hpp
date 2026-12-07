#pragma once

#include <drogon/orm/DbClient.h>
#include <drogon/utils/coroutine.h>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "domain/Club.hpp"

namespace matchday::repository {

// The only place that knows the SQL for clubs.
// Input and output are domain objects, never database rows.
class ClubRepository {
public:
    explicit ClubRepository(drogon::orm::DbClientPtr db);

    [[nodiscard]] drogon::Task<std::vector<domain::Club>> findAll() const;
    [[nodiscard]] drogon::Task<std::optional<domain::Club>> findById(std::int64_t id) const;

    // Returns std::nullopt if a club with this name already exists (UNIQUE constraint)
    [[nodiscard]] drogon::Task<std::optional<domain::Club>> create(
        std::string name, std::optional<std::string> city) const;

private:
    drogon::orm::DbClientPtr db_;
};

}  // namespace matchday::repository
