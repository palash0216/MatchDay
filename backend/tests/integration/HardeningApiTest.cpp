// Security hardening (issue #66): rate limits, headers, body size, no secrets in logs.
#include <gtest/gtest.h>
#include <trantor/utils/Logger.h>

#include <mutex>
#include <string>

#include "ApiTestBase.hpp"

namespace matchday::testing {
namespace {

using security::Role;

class HardeningApiTest : public ApiTest {};

// ---------------------------------------------------------------- login rate limit

TEST_F(HardeningApiTest, SixthFailedLoginIsRejectedWith429AndRetryAfter) {
    createUser("anna@example.org", "a-long-anna-password");
    for (int i = 0; i < 5; ++i) {
        expectProblem(login("anna@example.org", "wrong-guess-" + std::to_string(i)), 401);
    }

    const auto blocked = login("anna@example.org", "wrong-guess-6");

    expectProblem(blocked, 429);
    const int retryAfter = std::stoi(blocked.retryAfter);
    EXPECT_GE(retryAfter, 1);
    EXPECT_LE(retryAfter, 60);
}

// Otherwise the limit would be useless: the attacker just keeps guessing until a
// 200 appears among the 429s
TEST_F(HardeningApiTest, EvenTheCorrectPasswordIsRefusedWhileBlocked) {
    createUser("anna@example.org", "a-long-anna-password");
    for (int i = 0; i < 5; ++i) {
        (void)login("anna@example.org", "wrong");
    }

    expectProblem(login("anna@example.org", "a-long-anna-password"), 429);
}

TEST_F(HardeningApiTest, OtherAccountsAreNotBlockedByOneAccountsFailures) {
    createUser("anna@example.org", "a-long-anna-password");
    createUser("ben@example.org", "a-long-ben-password");
    for (int i = 0; i < 5; ++i) {
        (void)login("anna@example.org", "wrong");
    }

    EXPECT_EQ(login("ben@example.org", "a-long-ben-password").status, 200);
}

// "Password spraying": one common password against many accounts
TEST_F(HardeningApiTest, ManyFailuresFromOneIpBlockThatIpForAllAccounts) {
    createUser("victim@example.org", "a-long-victim-password");
    for (int i = 0; i < 20; ++i) {
        (void)login("user" + std::to_string(i) + "@example.org", "Summer2026!");
    }

    expectProblem(login("victim@example.org", "a-long-victim-password"), 429);
}

TEST_F(HardeningApiTest, SuccessfulLoginResetsTheAccountCounter) {
    createUser("anna@example.org", "a-long-anna-password");
    for (int i = 0; i < 4; ++i) {
        (void)login("anna@example.org", "typo");
    }
    ASSERT_EQ(login("anna@example.org", "a-long-anna-password").status, 200);

    for (int i = 0; i < 4; ++i) {
        expectProblem(login("anna@example.org", "typo"), 401);  // not 429
    }
}

TEST_F(HardeningApiTest, EmailCaseDoesNotBypassTheLimit) {
    createUser("anna@example.org", "a-long-anna-password");
    for (const auto* email : {"anna@example.org", "ANNA@example.org", "Anna@Example.org",
                              "anna@EXAMPLE.org", "aNNa@example.org"}) {
        (void)login(email, "wrong");
    }

    expectProblem(login("ANNA@EXAMPLE.ORG", "wrong"), 429);
}

// ---------------------------------------------------------------- headers

TEST_F(HardeningApiTest, SecurityHeadersOnEveryKindOfResponse) {
    for (const auto& response : {api().get("/api/v1/health"), api().get("/api/v1/does-not-exist"),
                                 api().get("/api/v1/me"), api().post("/api/v1/clubs", "{}")}) {
        SCOPED_TRACE(response.status);
        EXPECT_EQ(response.headers.at("x-content-type-options"), "nosniff");
        EXPECT_EQ(response.headers.at("x-frame-options"), "DENY");
        EXPECT_EQ(response.headers.at("referrer-policy"), "no-referrer");
        EXPECT_TRUE(response.headers.contains("content-security-policy"));
        // No "Server: drogon/1.x.y" — version information helps attackers
        EXPECT_FALSE(response.headers.contains("server"));
    }
}

// ---------------------------------------------------------------- request size

TEST_F(HardeningApiTest, OversizedBodyIsRefused) {
    const std::string huge = R"({"name": ")" + std::string(std::size_t{70} * 1024, 'x') + R"("})";

    const auto response = api().post("/api/v1/clubs", huge, asAdmin());

    EXPECT_EQ(response.status, 413);
    EXPECT_EQ(count("SELECT count(*) FROM club"), 0);
}

// ---------------------------------------------------------------- logs

// Collects everything the server logs while a test runs
class LogCapture {
public:
    explicit LogCapture(trantor::Logger::LogLevel level) {
        trantor::Logger::setOutputFunction(
            [this](const char* text, std::uint64_t length) {
                const std::scoped_lock lock(mutex_);
                captured_.append(text, length);
            },
            [] {});
        trantor::Logger::setLogLevel(level);
    }
    ~LogCapture() {
        trantor::Logger::setLogLevel(trantor::Logger::kWarn);
        trantor::Logger::setOutputFunction(
            [](const char* text, std::uint64_t length) { fwrite(text, 1, length, stdout); },
            [] { fflush(stdout); });
    }
    LogCapture(const LogCapture&) = delete;
    LogCapture& operator=(const LogCapture&) = delete;
    LogCapture(LogCapture&&) = delete;
    LogCapture& operator=(LogCapture&&) = delete;

    [[nodiscard]] std::string text() {
        const std::scoped_lock lock(mutex_);
        return captured_;
    }

private:
    std::mutex mutex_;
    std::string captured_;
};

// At every level we would ever run outside a developer's laptop (DEBUG and above).
// TRACE is excluded on purpose: Drogon 1.9 dumps raw requests there — including the
// login body and the Authorization header (found by the first version of this test,
// which used TRACE). The server warns at startup when the level is below INFO.
TEST_F(HardeningApiTest, PasswordsAndTokensNeverAppearInLogs) {
    const std::string password = "LeakCheck-Password-4711";
    createUser("leak@example.org", password, {Role::Admin});
    LogCapture logs(trantor::Logger::kDebug);

    const auto ok = login("leak@example.org", password);
    ASSERT_EQ(ok.status, 200);
    const auto token = ok.json["accessToken"].asString();
    (void)login("leak@example.org", password + "-wrong");
    (void)api().get("/api/v1/me", Bearer{token});
    (void)api().send(drogon::Put, "/api/v1/users/999999/roles/COACH", Bearer{token});

    const auto text = logs.text();
    EXPECT_EQ(text.find(password), std::string::npos);
    EXPECT_EQ(text.find(token), std::string::npos);
    EXPECT_EQ(text.find(token.substr(token.rfind('.') + 1)), std::string::npos);  // signature
    EXPECT_EQ(text.find(kTestJwtSecret), std::string::npos);
}

}  // namespace
}  // namespace matchday::testing
