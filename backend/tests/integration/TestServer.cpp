#include "TestServer.hpp"

#include <arpa/inet.h>
#include <drogon/drogon.h>
#include <gtest/gtest.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <sstream>
#include <stdexcept>

#include "TestDatabase.hpp"

namespace matchday::testing {

namespace {

// Stops the server after the last test (gtest calls TearDown once at the end)
class ServerEnvironment : public ::testing::Environment {
public:
    void TearDown() override {
        TestServer::instance().stop();
    }
};

// Registered during static initialisation, before main() runs the tests
// NOLINTBEGIN(cert-err58-cpp,cppcoreguidelines-owning-memory): gtest takes ownership
[[maybe_unused]] const auto* const kEnvironment =
    ::testing::AddGlobalTestEnvironment(new ServerEnvironment);
// NOLINTEND(cert-err58-cpp,cppcoreguidelines-owning-memory)

}  // namespace

// Ask the operating system for a free port: bind to port 0, read which one we got.
// (Tiny race until the server binds it — acceptable in tests.)
std::uint16_t findFreePort() {
    const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        throw std::runtime_error("socket() failed");
    }
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = 0;
    socklen_t length = sizeof(address);
    // NOLINTBEGIN(cppcoreguidelines-pro-type-reinterpret-cast): POSIX socket API
    const bool ok = ::bind(fd, reinterpret_cast<sockaddr*>(&address), length) == 0 &&
                    ::getsockname(fd, reinterpret_cast<sockaddr*>(&address), &length) == 0;
    // NOLINTEND(cppcoreguidelines-pro-type-reinterpret-cast)
    ::close(fd);
    if (!ok) {
        throw std::runtime_error("could not find a free port");
    }
    return ntohs(address.sin_port);
}

TestServer& TestServer::instance() {
    static TestServer server;
    return server;
}

TestServer::TestServer() {
    auto& database = TestDatabase::instance();
    if (!database.available()) {
        reason_ = database.reason();
        return;
    }

    try {
        const auto port = findFreePort();
        auto& app = drogon::app();
        app.addListener("127.0.0.1", port)
            .setThreadNum(2)
            .setLogLevel(trantor::Logger::kWarn)  // keep test output readable
            .disableSigtermHandling();
        // Fast hashing: logins in tests must not cost 67 ms each
        application_.emplace(
            database.client(),
            app::SecurityConfig{.jwtSecret = kTestJwtSecret,
                                .hashCost = security::HashCost::Fast,
                                .trustedProxies = security::TrustedProxies::parse(kTrustedProxy)},
            app::ImportConfig{.source = importSource_});  // never the real OpenLigaDB

        // app().run() blocks until quit(), so it gets its own thread
        serverThread_ = std::thread([] { drogon::app().run(); });

        clientLoop_.run();
        client_ = drogon::HttpClient::newHttpClient("http://127.0.0.1:" + std::to_string(port),
                                                    clientLoop_.getLoop());

        // Wait until the server answers (at most ~5 s). Until it listens, a request
        // fails with "Bad server address" — that is expected, so just try again.
        for (int attempt = 0; attempt < 100; ++attempt) {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            try {
                if (drogon::app().isRunning() && get("/api/v1/health").status == 200) {
                    return;
                }
            } catch (const std::runtime_error&) {
                continue;  // not listening yet
            }
        }
        reason_ = "Test server did not start on port " + std::to_string(port);
        client_.reset();
    } catch (const std::exception& error) {
        reason_ = std::string("Test server could not start: ") + error.what();
        client_.reset();
    }
}

void TestServer::resetLoginRateLimits() const {
    if (application_) {
        application_->resetLoginRateLimits();
    }
}

void TestServer::stop() {
    if (!serverThread_.joinable()) {
        return;
    }
    // quit() only works once the event loop runs; before that it would be lost
    // and join() would wait forever
    while (!drogon::app().isRunning()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    drogon::app().quit();
    serverThread_.join();
}

ApiResponse TestServer::execute(const drogon::HttpRequestPtr& request, const Bearer& auth) const {
    if (!auth.token.empty()) {
        request->addHeader("Authorization", "Bearer " + auth.token);
    }
    // Synchronous send: fine here, the test thread is not one of Drogon's loops
    constexpr double kTimeoutSeconds = 30.0;
    const auto [result, response] = client_->sendRequest(request, kTimeoutSeconds);
    if (result != drogon::ReqResult::Ok || !response) {
        throw std::runtime_error("HTTP request failed: " + drogon::to_string(result));
    }

    ApiResponse api;
    api.status = static_cast<int>(response->statusCode());
    api.contentType = response->getHeader("content-type");
    api.location = response->getHeader("location");
    api.cacheControl = response->getHeader("cache-control");
    api.wwwAuthenticate = response->getHeader("www-authenticate");
    api.retryAfter = response->getHeader("retry-after");
    for (const auto& [name, value] : response->headers()) {
        api.headers[name] = value;
    }
    api.body = std::string(response->body());
    if (const auto json = response->getJsonObject()) {
        api.json = *json;
    } else {
        // getJsonObject() only parses application/json; Problem JSON is parsed by hand
        Json::CharReaderBuilder builder;
        std::string errors;
        std::istringstream stream(api.body);
        if (!Json::parseFromStream(builder, stream, &api.json, &errors)) {
            api.json = Json::Value();
        }
    }
    return api;
}

ApiResponse TestServer::get(const std::string& path, const Bearer& auth) const {
    return send(drogon::Get, path, auth);
}

ApiResponse TestServer::send(drogon::HttpMethod method, const std::string& path,
                             const Bearer& auth) const {
    auto request = drogon::HttpRequest::newHttpRequest();
    request->setMethod(method);
    request->setPath(path.substr(0, path.find('?')));
    // Query string: ?a=1&b=2 -> parameters
    if (const auto question = path.find('?'); question != std::string::npos) {
        std::string query = path.substr(question + 1);
        std::size_t start = 0;
        while (start <= query.size()) {
            const auto end = std::min(query.find('&', start), query.size());
            const auto pair = query.substr(start, end - start);
            if (const auto equals = pair.find('='); equals != std::string::npos) {
                request->setParameter(pair.substr(0, equals), pair.substr(equals + 1));
            }
            start = end + 1;
        }
    }
    return execute(request, auth);
}

// post(path, body) is the order every HTTP client uses; a struct would only add noise
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
ApiResponse TestServer::post(const std::string& path, const std::string& body,
                             const Bearer& auth) const {
    auto request = drogon::HttpRequest::newHttpRequest();
    request->setMethod(drogon::Post);
    request->setPath(path);
    request->setBody(body);
    // Not addHeader("Content-Type"): Drogon manages that header itself and would send
    // its own default (text/plain) — the server would then not parse the body as JSON
    request->setContentTypeCode(drogon::CT_APPLICATION_JSON);
    return execute(request, auth);
}

ApiResponse TestServer::postJson(const std::string& path, const Json::Value& body,
                                 const Bearer& auth) const {
    Json::StreamWriterBuilder writer;
    writer["indentation"] = "";
    return post(path, Json::writeString(writer, body), auth);
}

ApiResponse TestServer::postJson(const std::string& path, const Json::Value& body,
                                 const std::map<std::string, std::string>& headers) const {
    Json::StreamWriterBuilder writer;
    writer["indentation"] = "";
    auto request = drogon::HttpRequest::newHttpRequest();
    request->setMethod(drogon::Post);
    request->setPath(path);
    request->setBody(Json::writeString(writer, body));
    request->setContentTypeCode(drogon::CT_APPLICATION_JSON);
    for (const auto& [name, value] : headers) {
        request->addHeader(name, value);
    }
    return execute(request, {});
}

}  // namespace matchday::testing
