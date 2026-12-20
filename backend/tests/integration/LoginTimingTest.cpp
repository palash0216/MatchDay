// No user enumeration through response TIME (issue #66).
// Uses the REAL production hash cost: with the fast test cost every login takes
// ~0 ms and a timing difference could not show up at all.
#include <gtest/gtest.h>
#include <trantor/net/EventLoopThread.h>

#include <chrono>
#include <memory>

#include "DatabaseTest.hpp"
#include "security/PasswordHasher.hpp"
#include "security/TokenService.hpp"
#include "service/AuthService.hpp"

namespace matchday::testing {
namespace {

class LoginTimingTest : public DatabaseTest {};

TEST_F(LoginTimingTest, UnknownEmailTakesAsLongAsAWrongPassword) {
    const auto hasher =
        std::make_shared<const security::PasswordHasher>(security::HashCost::Interactive);
    db()->execSqlSync(
        "INSERT INTO app_user (email, display_name, password_hash) VALUES ($1, 'T', $2)",
        std::string("known@example.org"), hasher->hash("the-real-password-123"));

    trantor::EventLoopThread hashingThread("test-hashing");
    hashingThread.run();
    const service::AuthService auth(
        std::make_shared<repository::UserRepository>(db()), hasher,
        std::make_shared<const security::TokenService>("timing-test-secret-that-is-long-enough!"),
        hashingThread.getLoop(),
        service::LoginLimits{.failuresPerAccount = 100, .failuresPerIp = 100});

    const auto timeOf = [&](const std::string& email) {
        const auto start = std::chrono::steady_clock::now();
        for (int i = 0; i < 3; ++i) {
            const auto result = run(
                auth.login({.email = email, .password = "wrong-password", .clientIp = "10.0.0.1"}));
            EXPECT_TRUE(std::holds_alternative<service::InvalidCredentials>(result));
        }
        return std::chrono::steady_clock::now() - start;
    };

    const auto wrongPassword = timeOf("known@example.org");
    const auto unknownEmail = timeOf("unknown@example.org");

    // Both do one Argon2 check per attempt (~67 ms). Without the dummy hash the
    // unknown email would answer ~50x faster. Generous bound: at least half as long.
    EXPECT_GT(unknownEmail * 2, wrongPassword)
        << "unknown: " << std::chrono::duration<double, std::milli>(unknownEmail).count()
        << " ms, wrong password: "
        << std::chrono::duration<double, std::milli>(wrongPassword).count() << " ms";
}

}  // namespace
}  // namespace matchday::testing
