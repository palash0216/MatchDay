#pragma once

#include <drogon/HttpClient.h>
#include <json/json.h>
#include <trantor/net/EventLoopThread.h>

#include <memory>
#include <optional>
#include <string>
#include <thread>

#include "app/Application.hpp"

namespace matchday::testing {

// Fixed secret for the test server (tests may create their own tokens with it)
inline constexpr const char* kTestJwtSecret = "test-secret-that-is-long-enough-for-hs256!";

// What a test needs from an HTTP response
struct ApiResponse {
    int status = 0;
    std::string contentType;
    std::string location;
    std::string cacheControl;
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

    [[nodiscard]] ApiResponse get(const std::string& path) const;
    [[nodiscard]] ApiResponse post(const std::string& path, const std::string& body) const;
    // Raw body (may be invalid JSON on purpose) vs. a JSON object. Different names,
    // because a string literal converts to both std::string and Json::Value.
    [[nodiscard]] ApiResponse postJson(const std::string& path, const Json::Value& body) const;
    [[nodiscard]] ApiResponse send(drogon::HttpMethod method, const std::string& path) const;

    void stop();

private:
    TestServer();
    [[nodiscard]] ApiResponse execute(const drogon::HttpRequestPtr& request) const;

    std::string reason_;
    std::optional<app::Application> application_;
    std::thread serverThread_;
    trantor::EventLoopThread clientLoop_{"api-test-client"};
    drogon::HttpClientPtr client_;
};

}  // namespace matchday::testing
