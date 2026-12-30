#pragma once

#include <drogon/orm/DbClient.h>
#include <drogon/utils/coroutine.h>

#include <string>

namespace matchday::app {

// The newest migration this build needs: the highest V###__*.sql in db/migrations,
// found by CMake at build time. A unit test checks it against the files.
inline constexpr int kRequiredSchemaVersion = MATCHDAY_SCHEMA_VERSION;

struct SchemaStatus {
    bool databaseUp = false;
    int current = 0;  // highest applied migration; 0 = none (fresh database)
    int required = kRequiredSchemaVersion;

    // A newer database is fine (migrations only add), an older one is not
    [[nodiscard]] bool ready() const {
        return databaseUp && current >= required;
    }
    // Why not ready, for logs and the readiness answer; empty if ready
    [[nodiscard]] std::string problem() const;
};

// Never throws: a database that cannot be asked is reported as down
[[nodiscard]] drogon::Task<SchemaStatus> checkSchema(drogon::orm::DbClientPtr db,
                                                     int required = kRequiredSchemaVersion);

}  // namespace matchday::app
