#pragma once

#include <drogon/HttpClient.h>
#include <json/json.h>
#include <trantor/net/EventLoopThread.h>

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <thread>

#include "TestImportSource.hpp"
#include "app/Application.hpp"

namespace matchday::testing {

// A port nobody listens on right now (bind to port 0, read which one we got)
std::uint16_t findFreePort();

// Fixed secret for the test server (tests may create their own tokens with it)
inline constexpr const char* kTestJwtSecret = "test-secret-that-is-long-enough-for-hs256!";

// An access token for a request. Its own type, so a token can never be passed
// where a path or a body is expected.
struct Bearer {
    std::string token;
};

// What a test needs from an HTTP response
struct ApiResponse {
    int status = 0;
    std::string contentType;
    std::string location;
    std::string cacheControl;
    std::string wwwAuthenticate;
    std::string retryAfter;
    std::map<std::string, std::string> headers;  // all, lower-case names
    std::string body;
    Json::Value json;  // null if the body is not JSON
};

// The real Matchday server, started ONCE per test run inside the test process:
// same Application wiring as main(), listening on a free port on 127.0.0.1,
// connected to the test database. Stopped by the global test environment.
class TestServer {
public:
    static TestServer& instance();

    [[nodiscard]] bool available() const {
        return client_ != nullptr;
    }
    [[nodiscard]] const std::string& reason() const {
        return reason_;
    }
    // e.g. "http://127.0.0.1:41237"
    [[nodiscard]] const std::string& baseUrl() const {
        return baseUrl_;
    }

    // Without a Bearer: anonymous request. With one: Authorization: Bearer <token>
    [[nodiscard]] ApiResponse get(const std::string& path, const Bearer& auth = {}) const;
    [[nodiscard]] ApiResponse post(const std::string& path, const std::string& body,
                                   const Bearer& auth = {}) const;
    // Raw body (may be invalid JSON on purpose) vs. a JSON object. Different names,
    // because a string literal converts to both std::string and Json::Value.
    [[nodiscard]] ApiResponse postJson(const std::string& path, const Json::Value& body,
                                       const Bearer& auth = {}) const;
    // With extra request headers, e.g. {{"X-Forwarded-For", "203.0.113.7"}}
    [[nodiscard]] ApiResponse postJson(const std::string& path, const Json::Value& body,
                                       const std::map<std::string, std::string>& headers) const;
    [[nodiscard]] ApiResponse send(drogon::HttpMethod method, const std::string& path,
                                   const Bearer& auth = {}) const;

    void stop();

    // Fresh login rate-limit counters (all tests come from 127.0.0.1)
    void resetLoginRateLimits() const;

    // Requests currently between routing and response (graceful shutdown counter)
    [[nodiscard]] int inFlightRequests() const {
        return application_ ? application_->inFlightRequests() : -1;
    }

    // The test server treats 127.0.0.1 (every test request) as a trusted reverse proxy,
    // so tests can name a client with X-Forwarded-For
    static constexpr const char* kTrustedProxy = "127.0.0.1";

    // What POST /api/v1/imports imports from (instead of OpenLigaDB)
    [[nodiscard]] TestImportSource& importSource() const {
        return *importSource_;
    }

private:
    TestServer();
    [[nodiscard]] ApiResponse execute(const drogon::HttpRequestPtr& request,
                                      const Bearer& auth) const;

    std::string reason_;
    std::string baseUrl_;
    std::shared_ptr<TestImportSource> importSource_ = std::make_shared<TestImportSource>();
    std::optional<app::Application> application_;
    std::thread serverThread_;
    trantor::EventLoopThread clientLoop_{"api-test-client"};
    drogon::HttpClientPtr client_;
};

}  // namespace matchday::testing
