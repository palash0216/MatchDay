#include "api/ErrorMapping.hpp"

#include <drogon/orm/Exception.h>

#include "service/ServiceErrors.hpp"

namespace matchday::api {

MappedError mapException(const std::exception& error) {
    // Errors the services report on purpose: their messages are safe to show
    if (dynamic_cast<const service::NotFoundError*>(&error) != nullptr) {
        return {.problem = {.status = drogon::k404NotFound,
                            .type = "not-found",
                            .title = "Not found",
                            .detail = error.what()}};
    }
    if (dynamic_cast<const service::ConflictError*>(&error) != nullptr) {
        return {.problem = {.status = drogon::k409Conflict,
                            .type = "conflict",
                            .title = "Conflict",
                            .detail = error.what()}};
    }
    if (dynamic_cast<const service::UnprocessableError*>(&error) != nullptr) {
        return {.problem = {.status = drogon::k422UnprocessableEntity,
                            .type = "unprocessable",
                            .title = "Request cannot be processed",
                            .detail = error.what()}};
    }

    // Integrity constraint violation (SQLSTATE 23xxx): the data contradicts a rule.
    // The SQL message would leak table and column names -> generic text.
    // Note: some Drogon versions report constraint violations as a plain Failure
    // without SQLSTATE (checked with 1.8.7) — those fall through to 500, which is
    // still correct: our services should have prevented the violation.
    if (const auto* sql = dynamic_cast<const drogon::orm::SqlError*>(&error);
        sql != nullptr && sql->sqlState().starts_with("23")) {
        return {.problem = {.status = drogon::k409Conflict,
                            .type = "conflict",
                            .title = "Conflict",
                            .detail = "The request conflicts with existing data."},
                .unexpected = true};
    }

    if (dynamic_cast<const drogon::orm::BrokenConnection*>(&error) != nullptr ||
        dynamic_cast<const drogon::orm::TimeoutError*>(&error) != nullptr) {
        return {.problem = {.status = drogon::k503ServiceUnavailable,
                            .type = "database-unavailable",
                            .title = "Database unavailable",
                            .detail = "Please try again in a moment."},
                .unexpected = true};
    }

    return {.problem = {.status = drogon::k500InternalServerError,
                        .type = "internal-error",
                        .title = "Internal server error",
                        .detail = "An unexpected error occurred."},
            .unexpected = true};
}

}  // namespace matchday::api
