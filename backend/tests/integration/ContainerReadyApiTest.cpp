// Behaviour that matters once the server runs in a container behind a reverse proxy
// (issue: backend ready for containers): client IP, readiness, requests in flight.
#include <drogon/drogon.h>
#include <sys/wait.h>

#include <cstdlib>
#include <map>
#include <string>

#include "ApiTestBase.hpp"
#include "app/SchemaCheck.hpp"

namespace matchday::testing {
namespace {

class ClientIpApiTest : public ApiTest {
protected:
    // A failed login, as if the reverse proxy forwarded it for `forwardedFor`
    static int failedLoginVia(const std::string& forwardedFor) {
        Json::Value body;
        body["email"] = "victim@test.example";
        body["password"] = "wrong-password";
        return api()
            .postJson("/api/v1/auth/login", body, {{"X-Forwarded-For", forwardedFor}})
            .status;
    }
};

// Behind the proxy every request comes from the proxy. If the limiter used that
// address, one client's failures would lock out every user of the site.
TEST_F(ClientIpApiTest, EachForwardedClientHasItsOwnLoginLimit) {
    for (int attempt = 0; attempt < 5; ++attempt) {
        EXPECT_EQ(failedLoginVia("203.0.113.1"), 401);
    }
    EXPECT_EQ(failedLoginVia("203.0.113.1"), 429);
    EXPECT_EQ(failedLoginVia("203.0.113.2"), 401) << "another client must not be blocked";
}

// The client can write anything into X-Forwarded-For; our proxy APPENDS the real
// address. Only that rightmost one counts, so a changing invented prefix is useless.
TEST_F(ClientIpApiTest, InventedAddressesDoNotEscapeTheLimit) {
    for (int attempt = 0; attempt < 5; ++attempt) {
        EXPECT_EQ(failedLoginVia("6.6.6." + std::to_string(attempt) + ", 203.0.113.9"), 401);
    }
    EXPECT_EQ(failedLoginVia("6.6.6.99, 203.0.113.9"), 429);
}

TEST_F(ClientIpApiTest, ABrokenHeaderCountsAsTheProxyItself) {
    for (int attempt = 0; attempt < 5; ++attempt) {
        EXPECT_EQ(failedLoginVia("unknown"), 401);
    }
    EXPECT_EQ(failedLoginVia("garbage"), 429) << "both fell back to the peer 127.0.0.1";
}

using ReadinessApiTest = ApiTest;

TEST_F(ReadinessApiTest, ReportsTheSchemaVersion) {
    const auto ready = api().get("/api/v1/health/ready");
    EXPECT_EQ(ready.status, 200) << ready.body;
    EXPECT_EQ(ready.json["status"].asString(), "ok");
    EXPECT_EQ(ready.json["schema"]["current"].asInt(), app::kRequiredSchemaVersion);
    EXPECT_EQ(ready.json["schema"]["required"].asInt(), app::kRequiredSchemaVersion);
    EXPECT_FALSE(ready.json.isMember("reason"));
}

// The newest migration is "forgotten" for the duration of the test, and put back
// afterwards even if an assertion fails (other tests and runs need it)
class SchemaBehind {
public:
    explicit SchemaBehind(drogon::orm::DbClientPtr db) : db_(std::move(db)) {
        const auto row = db_->execSqlSync(
            "DELETE FROM schema_migrations WHERE version = $1 "
            "RETURNING description, checksum, applied_at",
            app::kRequiredSchemaVersion);
        description_ = row[0]["description"].as<std::string>();
        checksum_ = row[0]["checksum"].as<std::string>();
        appliedAt_ = row[0]["applied_at"].as<std::string>();
    }
    SchemaBehind(const SchemaBehind&) = delete;
    SchemaBehind& operator=(const SchemaBehind&) = delete;
    SchemaBehind(SchemaBehind&&) = delete;
    SchemaBehind& operator=(SchemaBehind&&) = delete;
    ~SchemaBehind() {
        db_->execSqlSync(
            "INSERT INTO schema_migrations (version, description, checksum, applied_at) "
            "VALUES ($1, $2, $3, $4::timestamptz)",
            app::kRequiredSchemaVersion, description_, checksum_, appliedAt_);
    }

private:
    drogon::orm::DbClientPtr db_;
    std::string description_;
    std::string checksum_;
    std::string appliedAt_;
};

// The Phase 8 mistake (dev database on V002) now shows up at once, with the fix
TEST_F(ReadinessApiTest, ADatabaseBehindTheCodeIsNotReady) {
    const SchemaBehind behind(db());
    const auto ready = api().get("/api/v1/health/ready");
    EXPECT_EQ(ready.status, 503) << ready.body;
    EXPECT_EQ(ready.json["status"].asString(), "unavailable");
    EXPECT_EQ(ready.json["database"].asString(), "up");
    EXPECT_EQ(ready.json["schema"]["current"].asInt(), app::kRequiredSchemaVersion - 1);
    EXPECT_NE(ready.json["reason"].asString().find("matchday-migrate"), std::string::npos)
        << ready.body;
    // Liveness does not care: the process is fine, restarting it would not help
    EXPECT_EQ(api().get("/api/v1/health").status, 200);
}

using InFlightApiTest = ApiTest;

// Shutdown waits until this counter is 0. If any kind of response forgot to count
// down, every shutdown would wait for the full deadline.
TEST_F(InFlightApiTest, EveryKindOfResponseCountsDown) {
    EXPECT_EQ(api().get("/api/v1/health").status, 200);
    EXPECT_EQ(api().get("/api/v1/no-such-endpoint").status, 404);
    EXPECT_EQ(api().send(drogon::Delete, "/api/v1/health").status, 405);
    EXPECT_EQ(api().post("/api/v1/auth/login", "{not json").status, 400);
    EXPECT_EQ(api().get("/api/v1/me").status, 401);
    EXPECT_EQ(api().get("/api/v1/seasons/999999").status, 404);
    // too large: Drogon's parser answers before any advice runs (neither +1 nor -1)
    EXPECT_EQ(api().post("/api/v1/auth/login", std::string(std::size_t{100} * 1024, 'x')).status,
              413);
    EXPECT_EQ(api().inFlightRequests(), 0);
}

}  // namespace
}  // namespace matchday::testing

namespace matchday::testing {
namespace {

// The Docker HEALTHCHECK command, run like Docker runs it: no database URL, no secret
int healthcheck(const std::string& url) {
    const std::string command =
        std::string("env -i ") + MATCHDAY_ADMIN_BINARY + " healthcheck " + url + " >/dev/null 2>&1";
    return WEXITSTATUS(std::system(command.c_str()));  // NOLINT(cert-env33-c): test only
}

using HealthcheckCliTest = ApiTest;

TEST_F(HealthcheckCliTest, HealthyWhenTheUrlAnswers200) {
    EXPECT_EQ(healthcheck(api().baseUrl() + "/api/v1/health/ready"), 0);
    EXPECT_EQ(healthcheck(api().baseUrl() + "/api/v1/health"), 0);
}

TEST_F(HealthcheckCliTest, UnhealthyOnAnyOtherAnswer) {
    EXPECT_EQ(healthcheck(api().baseUrl() + "/api/v1/no-such-endpoint"), 1);  // 404
    const SchemaBehind behind(db());
    EXPECT_EQ(healthcheck(api().baseUrl() + "/api/v1/health/ready"), 1);  // 503
}

TEST_F(HealthcheckCliTest, UnhealthyWhenNothingListens) {
    EXPECT_EQ(healthcheck("http://127.0.0.1:" + std::to_string(findFreePort()) + "/"), 1);
    EXPECT_EQ(healthcheck("https://127.0.0.1:8080/"), 1) << "only http:// is accepted";
}

}  // namespace
}  // namespace matchday::testing
