// Exception -> HTTP status (no database needed; lives here because it links matchday_app)
#include <drogon/orm/Exception.h>
#include <gtest/gtest.h>

#include <stdexcept>

#include "api/ErrorMapping.hpp"
#include "service/ServiceErrors.hpp"

namespace matchday::api {
namespace {

TEST(ErrorMapping, ServiceErrorsKeepTheirMessage) {
    const auto notFound = mapException(service::NotFoundError("User 7 does not exist."));
    EXPECT_EQ(notFound.problem.status, drogon::k404NotFound);
    EXPECT_EQ(notFound.problem.detail, "User 7 does not exist.");
    EXPECT_FALSE(notFound.unexpected);

    EXPECT_EQ(mapException(service::ConflictError("x")).problem.status, drogon::k409Conflict);
    EXPECT_EQ(mapException(service::UnprocessableError("x")).problem.status,
              drogon::k422UnprocessableEntity);
}

// Found by mutation testing: a foreign key violation was answered with
// "503 Database unavailable" — wrong for clients and for monitoring
TEST(ErrorMapping, ConstraintViolationIs409WithoutLeakingSql) {
    const drogon::orm::SqlError foreignKey(
        R"(insert or update on table "user_role" violates foreign key constraint)",
        "INSERT INTO user_role ...", "23503");

    const auto mapped = mapException(foreignKey);

    EXPECT_EQ(mapped.problem.status, drogon::k409Conflict);
    EXPECT_EQ(mapped.problem.detail.find("user_role"), std::string::npos);
    EXPECT_TRUE(mapped.unexpected);  // still logged: our code should have prevented it
}

TEST(ErrorMapping, OnlyUnreachableDatabaseIs503) {
    EXPECT_EQ(mapException(drogon::orm::BrokenConnection("connection lost")).problem.status,
              drogon::k503ServiceUnavailable);
    EXPECT_EQ(mapException(drogon::orm::TimeoutError("timeout")).problem.status,
              drogon::k503ServiceUnavailable);
}

TEST(ErrorMapping, BugsAre500AndNeverShowDetails) {
    const drogon::orm::SqlError syntax("syntax error at or near \"SELEC\"", "SELEC 1", "42601");

    for (const auto& mapped :
         {mapException(syntax), mapException(drogon::orm::ConversionError("bad cast")),
          mapException(std::runtime_error("secret internal detail"))}) {
        EXPECT_EQ(mapped.problem.status, drogon::k500InternalServerError);
        EXPECT_EQ(mapped.problem.detail, "An unexpected error occurred.");
        EXPECT_TRUE(mapped.unexpected);
    }
}

}  // namespace
}  // namespace matchday::api
