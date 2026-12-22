#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace matchday::importer::testing {

// One scripted answer. The stub plays them back in order, one per request.
struct StubResponse {
    int status = 200;
    std::string body = "[]";
    std::vector<std::pair<std::string, std::string>> headers{
        {"Content-Type", "application/json; charset=utf-8"}};
    std::chrono::milliseconds delay{0};  // wait before answering (timeout tests)
    std::string raw{};                   // if set: sent INSTEAD of a proper HTTP response
};

// A tiny HTTP/1.1 server on 127.0.0.1 with a random free port, written with plain
// POSIX sockets. Why not Drogon? drogon::app() is a singleton the integration tests
// already use, and a stub must be able to misbehave (be slow, answer 503, send HTML)
// on purpose, which is easiest when we write every byte ourselves.
//
// Each connection gets its own thread and is closed after one response.
class StubHttpServer {
public:
    StubHttpServer();
    StubHttpServer(const StubHttpServer&) = delete;
    StubHttpServer& operator=(const StubHttpServer&) = delete;
    StubHttpServer(StubHttpServer&&) = delete;
    StubHttpServer& operator=(StubHttpServer&&) = delete;
    ~StubHttpServer();

    void enqueue(StubResponse response);
    [[nodiscard]] std::string baseUrl() const;
    [[nodiscard]] std::size_t requestCount() const;
    [[nodiscard]] std::vector<std::string> requests() const;  // raw request heads

private:
    void acceptLoop();
    void handle(int fd);

    int listenFd_ = -1;
    std::uint16_t port_ = 0;
    std::atomic<bool> stopping_{false};
    mutable std::mutex mutex_;
    std::deque<StubResponse> responses_;
    std::vector<std::string> requests_;
    std::vector<std::thread> workers_;
    std::thread acceptThread_;
};

}  // namespace matchday::importer::testing
