#include "TestDatabase.hpp"

#include <cstdlib>
#include <exception>

#include "db/Migrator.hpp"

namespace matchday::testing {

bool isTestDatabaseName(std::string_view name) {
    constexpr std::string_view kSuffix = "_test";
    return name.size() > kSuffix.size() && name.ends_with(kSuffix);
}

TestDatabase& TestDatabase::instance() {
    // Function-local static: created on first use, exactly once, thread-safe (C++11)
    static TestDatabase database;
    return database;
}

TestDatabase::TestDatabase() {
    const char* url = std::getenv("MATCHDAY_TEST_DATABASE_URL");
    if (url == nullptr || *url == '\0') {
        reason_ =
            "MATCHDAY_TEST_DATABASE_URL is not set (start Docker and run: "
            "set -a; source ../.env; set +a)";
        return;
    }
    url_ = url;

    try {
        // Force UTC for every test session, like the official Postgres Docker image.
        // Code that only works because the server happens to run in Europe/Berlin
        // (e.g. naive "timestamptz + interval" across DST) must fail here.
        const auto clientUrl = url_ + (url_.find('?') == std::string::npos ? "?" : "&") +
                               "options=-c%20TimeZone%3DUTC";
        auto client = drogon::orm::DbClient::newPgClient(clientUrl, 2);
        client->setTimeout(5.0);

        const auto name =
            client->execSqlSync("SELECT current_database() AS name")[0]["name"].as<std::string>();
        if (!isTestDatabaseName(name)) {
            reason_ = "Refusing to run: database '" + name +
                      "' does not end with _test. Integration tests delete all data.";
            return;
        }

        // MATCHDAY_MIGRATIONS_DIR is set by tests/CMakeLists.txt
        db::runMigrations(url_, MATCHDAY_MIGRATIONS_DIR);
        db_ = std::move(client);
    } catch (const std::exception& error) {
        reason_ = std::string("Test database not usable: ") + error.what();
    }
}

void TestDatabase::truncateAll() const {
    // The table list comes from the database itself, so new tables in later
    // migrations are cleaned automatically.
    const auto tables = db_->execSqlSync(
        "SELECT string_agg(quote_ident(tablename), ', ') AS tables FROM pg_tables "
        "WHERE schemaname = 'public' AND tablename <> 'schema_migrations'");
    if (tables[0]["tables"].isNull()) {
        return;
    }
    db_->execSqlSync("TRUNCATE " + tables[0]["tables"].as<std::string>() +
                     " RESTART IDENTITY CASCADE");
}

}  // namespace matchday::testing
