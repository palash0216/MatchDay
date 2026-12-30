#include "app/SchemaCheck.hpp"

#include <drogon/orm/Exception.h>

namespace matchday::app {

namespace {
// PostgreSQL error code: the table does not exist (no migration ever ran)
constexpr const char* kUndefinedTable = "42P01";
}  // namespace

std::string SchemaStatus::problem() const {
    if (!databaseUp) {
        return "database unreachable";
    }
    if (current < required) {
        return "database schema is at V" + std::to_string(current) + ", this server needs V" +
               std::to_string(required) + ": run matchday-migrate";
    }
    return {};
}

drogon::Task<SchemaStatus> checkSchema(drogon::orm::DbClientPtr db, int required) {
    SchemaStatus status{.required = required};
    try {
        const auto result = co_await db->execSqlCoro(
            "SELECT COALESCE(MAX(version), 0) AS v FROM schema_migrations");
        status.current = result[0]["v"].as<int>();
        status.databaseUp = true;
    } catch (const drogon::orm::SqlError& e) {
        if (e.sqlState() == kUndefinedTable) {
            status.databaseUp = true;  // reachable, just never migrated
        } else {
            LOG_WARN << "Schema check failed: " << e.what();
        }
    } catch (const drogon::orm::DrogonDbException& e) {
        LOG_WARN << "Schema check failed: " << e.base().what();
    }
    co_return status;
}

}  // namespace matchday::app
