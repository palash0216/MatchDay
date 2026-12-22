#include <gtest/gtest.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "StubHttpServer.hpp"
#include "importer/SafeHttpClient.hpp"

namespace matchday::importer {
namespace {

using namespace std::chrono_literals;
using testing::StubHttpServer;
using testing::StubResponse;

// Talks to a local stub. Sleeping is recorded instead of done, so a test with three
// retries still runs in milliseconds, and we can check exactly how long it WOULD wait.
class SafeHttpClientTest : public ::testing::Test {
protected:
    StubHttpServer stub;
    std::vector<std::chrono::milliseconds> sleeps;

    // GCC warns about designated initializers that skip members, so tests change
    // single fields of a default config instead: client(with([](auto& c) { ... }))
    template <typename Change>
    static HttpClientConfig with(Change change) {
        HttpClientConfig config;
        change(config);
        return config;
    }

    std::unique_ptr<SafeHttpClient> client(HttpClientConfig config = {}) {
        if (config.baseUrl == kOpenLigaDbBaseUrl) {
            config.baseUrl = stub.baseUrl();
        }
        return std::make_unique<SafeHttpClient>(
            config, [] { return 1.0; },
            [this](std::chrono::milliseconds d) { sleeps.push_back(d); });
    }

    // Runs the call and returns the FetchError it must throw
    template <typename Call>
    static FetchError expectFetchError(Call&& call) {
        try {
            std::forward<Call>(call)();
        } catch (const FetchError& e) {
            return e;
        }
        ADD_FAILURE() << "expected a FetchError";
        return {FetchError::Kind::Network, "none", 0};
    }
};

TEST_F(SafeHttpClientTest, ReturnsTheBodyOfA200) {
    stub.enqueue({.body = R"([{"matchID":1}])"});
    const auto response = client()->getJson("/getmatchdata/bl1/2024/1");
    EXPECT_EQ(response.body, R"([{"matchID":1}])");
    EXPECT_EQ(response.attempts, 1);
}

TEST_F(SafeHttpClientTest, SendsAPoliteGetWithOurUserAgent) {
    stub.enqueue({});
    (void)client()->getJson("/getavailableteams/bl1/2024");
    ASSERT_EQ(stub.requestCount(), 1U);
    // Header names are case-insensitive (Drogon sends "user-agent"), so compare lowercase
    auto head = stub.requests().front();
    std::ranges::transform(head, head.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    EXPECT_EQ(head.rfind("get /getavailableteams/bl1/2024 http/1.1\r\n", 0), 0U) << head;
    EXPECT_NE(head.find("user-agent: matchday/"), std::string::npos) << head;
    EXPECT_NE(head.find("accept: application/json"), std::string::npos) << head;
    EXPECT_EQ(head.find("cookie"), std::string::npos) << head;
}

TEST_F(SafeHttpClientTest, RetriesATemporaryErrorWithBackoff) {
    stub.enqueue({.status = 503, .body = "busy"});
    stub.enqueue({.status = 502, .body = "busy"});
    stub.enqueue({.body = "[1]"});
    const auto response = client()->getJson("/x");
    EXPECT_EQ(response.body, "[1]");
    EXPECT_EQ(response.attempts, 3);
    // jitter fixed at 1.0 -> exactly the cap: 500 ms, then 1 s
    EXPECT_EQ(sleeps, (std::vector<std::chrono::milliseconds>{500ms, 1'000ms}));
}

TEST_F(SafeHttpClientTest, ObeysRetryAfterOn429) {
    stub.enqueue(
        {.status = 429, .headers = {{"Retry-After", "7"}, {"Content-Type", "text/plain"}}});
    stub.enqueue({});
    EXPECT_EQ(client()->getJson("/x").attempts, 2);
    EXPECT_EQ(sleeps, (std::vector<std::chrono::milliseconds>{7'000ms}));
}

TEST_F(SafeHttpClientTest, GivesUpOnARetryAfterThatIsTooLong) {
    stub.enqueue({.status = 429, .headers = {{"Retry-After", "3600"}}});
    const auto error = expectFetchError([&] { (void)client()->getJson("/x"); });
    EXPECT_EQ(error.kind(), FetchError::Kind::HttpStatus);
    EXPECT_EQ(error.status(), 429);
    EXPECT_EQ(stub.requestCount(), 1U);
    EXPECT_TRUE(sleeps.empty());
}

TEST_F(SafeHttpClientTest, GivesUpAfterMaxAttempts) {
    for (int i = 0; i < 5; ++i) {
        stub.enqueue({.status = 503});
    }
    const auto error = expectFetchError([&] { (void)client()->getJson("/x"); });
    EXPECT_EQ(error.kind(), FetchError::Kind::HttpStatus);
    EXPECT_EQ(error.status(), 503);
    EXPECT_EQ(error.attempts(), 3);
    EXPECT_EQ(stub.requestCount(), 3U);
    EXPECT_STREQ(error.what(), "HTTP 503 for /x after 3 attempts");
}

TEST_F(SafeHttpClientTest, DoesNotRetryAPermanentError) {
    stub.enqueue({.status = 404, .body = "unknown league"});
    const auto error = expectFetchError([&] { (void)client()->getJson("/getmatchdata/xyz/2024"); });
    EXPECT_EQ(error.status(), 404);
    EXPECT_EQ(error.attempts(), 1);
    EXPECT_EQ(stub.requestCount(), 1U);
}

// A redirect could send us to a host we never chose (SSRF through the back door)
TEST_F(SafeHttpClientTest, DoesNotFollowRedirects) {
    stub.enqueue(
        {.status = 301, .headers = {{"Location", "http://169.254.169.254/latest/meta-data"}}});
    const auto error = expectFetchError([&] { (void)client()->getJson("/x"); });
    EXPECT_EQ(error.kind(), FetchError::Kind::HttpStatus);
    EXPECT_EQ(error.status(), 301);
    EXPECT_EQ(stub.requestCount(), 1U);
}

TEST_F(SafeHttpClientTest, RejectsUnsafePathsWithoutSendingAnything) {
    const auto http = client();
    for (const char* path :
         {"", "x", "/../etc/passwd", "/a/../b", "//evil.example/x", "//localhost/admin",
          "/a?league=bl1", "/a#b", "/a%2e%2e", "/user@evil.example", "/a:80", "/a b",
          "/a\r\nHost: evil", "/a.json", "http://evil.example/"}) {
        const auto error = expectFetchError([&] { (void)http->getJson(path); });
        EXPECT_EQ(error.kind(), FetchError::Kind::InvalidPath) << path;
    }
    EXPECT_EQ(stub.requestCount(), 0U);
}

TEST_F(SafeHttpClientTest, AcceptsTheOpenLigaDbPaths) {
    for (const char* path : {"/getmatchdata/bl1/2024", "/getmatchdata/bl1/2024/1",
                             "/getavailableteams/bl1/2024", "/getmatchdata/bl1_x-2/2024"}) {
        EXPECT_TRUE(SafeHttpClient::isSafePath(path)) << path;
    }
    EXPECT_FALSE(SafeHttpClient::isSafePath("/" + std::string(200, 'a')));  // too long
}

TEST_F(SafeHttpClientTest, RejectsAResponseThatIsTooLarge) {
    stub.enqueue({.body = std::string(2'048, 'x')});
    const auto error = expectFetchError(
        [&] { (void)client(with([](auto& c) { c.maxBodyBytes = 1'024; }))->getJson("/x"); });
    EXPECT_EQ(error.kind(), FetchError::Kind::TooLarge);
    EXPECT_EQ(stub.requestCount(), 1U);  // retrying would get the same answer
}

// e.g. a captive portal or error page that answers 200 with HTML
TEST_F(SafeHttpClientTest, RejectsAResponseThatIsNotJson) {
    stub.enqueue({.body = "<html>Login</html>", .headers = {{"Content-Type", "text/html"}}});
    const auto error = expectFetchError([&] { (void)client()->getJson("/x"); });
    EXPECT_EQ(error.kind(), FetchError::Kind::NotJson);
}

TEST_F(SafeHttpClientTest, ContentTypeCheckIgnoresCase) {
    stub.enqueue({.headers = {{"Content-Type", "Application/JSON"}}});
    EXPECT_NO_THROW((void)client()->getJson("/x"));
}

TEST_F(SafeHttpClientTest, TimesOutASlowServerAndRetries) {
    stub.enqueue({.body = "[\"slow\"]", .delay = 1'500ms});
    stub.enqueue({.body = "[\"fast\"]"});
    const auto started = std::chrono::steady_clock::now();
    const auto response = client(with([](auto& c) { c.timeout = 300ms; }))->getJson("/x");
    const auto took = std::chrono::steady_clock::now() - started;
    EXPECT_EQ(response.body, "[\"fast\"]");
    EXPECT_EQ(response.attempts, 2);
    EXPECT_LT(took, 1'200ms);  // did NOT wait for the slow answer
}

TEST_F(SafeHttpClientTest, ReportsATimeoutWhenEveryAttemptIsTooSlow) {
    for (int i = 0; i < 2; ++i) {
        stub.enqueue({.delay = 1'000ms});
    }
    const auto error = expectFetchError([&] {
        (void)client(with([](auto& c) {
            c.timeout = 200ms;
            c.retry.maxAttempts = 2;
        }))->getJson("/x");
    });
    EXPECT_EQ(error.kind(), FetchError::Kind::Timeout);
    EXPECT_EQ(error.attempts(), 2);
}

// Something that is not HTTP at all (a misconfigured proxy, a different protocol)
TEST_F(SafeHttpClientTest, GarbageInsteadOfHttpIsANetworkErrorAndRetried) {
    for (int i = 0; i < 3; ++i) {
        stub.enqueue({.raw = "SSH-2.0-OpenSSH_9.6\r\n"});
    }
    const auto error = expectFetchError([&] { (void)client()->getJson("/x"); });
    EXPECT_EQ(error.kind(), FetchError::Kind::Network) << error.what();
    EXPECT_EQ(error.attempts(), 3);
}

TEST_F(SafeHttpClientTest, ReportsANetworkErrorWhenNobodyListens) {
    std::string deadUrl;
    {
        const StubHttpServer gone;  // grab a free port, then close it again
        deadUrl = gone.baseUrl();
    }
    const auto error = expectFetchError(
        [&] { (void)client(with([&](auto& c) { c.baseUrl = deadUrl; }))->getJson("/x"); });
    EXPECT_EQ(error.kind(), FetchError::Kind::Network);
    EXPECT_EQ(error.attempts(), 3) << error.what();  // the server may be restarting: retried
}

}  // namespace
}  // namespace matchday::importer
