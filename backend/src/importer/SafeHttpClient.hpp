#pragma once

#include <drogon/HttpClient.h>
#include <trantor/net/EventLoopThread.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include "importer/RetryPolicy.hpp"

namespace matchday::importer {

// The only place external data may come from. Fixed in code, never taken from a request:
// a user can choose WHAT to import (league, season), never WHERE from (no SSRF).
inline constexpr std::string_view kOpenLigaDbBaseUrl = "https://api.openligadb.de";

struct HttpClientConfig {
    std::string baseUrl{kOpenLigaDbBaseUrl};    // scheme + host [+ port]; tests: local stub
    std::chrono::milliseconds timeout{10'000};  // per attempt
    std::size_t maxBodyBytes = std::size_t{4} * 1024 * 1024;  // a full season is ~1.5 MiB
    std::string userAgent = "Matchday/0.6 (+https://github.com/palash0216/MatchDay)";
    RetryConfig retry;
};

struct FetchResponse {
    std::string body;
    int attempts = 0;
};

// Why a fetch failed. The importer stores what() in import_run.error.
class FetchError : public std::runtime_error {
public:
    enum class Kind : std::uint8_t {
        InvalidPath,  // rejected before anything was sent
        Network,      // connection refused/reset, DNS, bad response
        Timeout,
        Tls,         // handshake or certificate problem: never retried
        HttpStatus,  // non-200 answer (after retries, if retryable)
        TooLarge,
        NotJson,
    };

    // attempts and status are both plain ints by nature; the tests check each one
    // separately, so a swap would show
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
    FetchError(Kind kind, const std::string& message, int attempts, int status = 0)
        : std::runtime_error(message), kind_(kind), attempts_(attempts), status_(status) {}

    [[nodiscard]] Kind kind() const {
        return kind_;
    }
    [[nodiscard]] int attempts() const {
        return attempts_;
    }
    [[nodiscard]] int status() const {
        return status_;
    }

private:
    Kind kind_;
    int attempts_;
    int status_;
};

// What the importer depends on. Tests of the importer (next steps) use a fake
// that returns the recorded JSON files, no network at all.
class JsonFetcher {
public:
    JsonFetcher() = default;
    JsonFetcher(const JsonFetcher&) = delete;
    JsonFetcher& operator=(const JsonFetcher&) = delete;
    JsonFetcher(JsonFetcher&&) = delete;
    JsonFetcher& operator=(JsonFetcher&&) = delete;
    virtual ~JsonFetcher() = default;

    // GET baseUrl + path, expecting 200 + JSON. Throws FetchError.
    virtual FetchResponse getJson(const std::string& path) = 0;
};

// HTTP GET with everything a call to someone else's server needs:
//   - fixed base URL, path checked against a strict allow-list of characters
//   - timeout per attempt, retries with backoff + jitter, Retry-After obeyed
//   - no redirects (Drogon does not follow them; a 3xx is an error)
//   - response size limit, Content-Type must be JSON
//   - honest User-Agent, so the API operator can see who is calling
//
// BLOCKING. Runs its own event loop thread, so it can be called from any thread
// EXCEPT Drogon's I/O threads (that would block request handling). The importer calls
// it from a background thread.
class SafeHttpClient final : public JsonFetcher {
public:
    using Sleep = std::function<void(std::chrono::milliseconds)>;

    explicit SafeHttpClient(HttpClientConfig config,
                            RetryPolicy::Jitter jitter = RetryPolicy::randomJitter,
                            Sleep sleep = realSleep);
    SafeHttpClient(const SafeHttpClient&) = delete;
    SafeHttpClient& operator=(const SafeHttpClient&) = delete;
    SafeHttpClient(SafeHttpClient&&) = delete;
    SafeHttpClient& operator=(SafeHttpClient&&) = delete;
    ~SafeHttpClient() override;

    FetchResponse getJson(const std::string& path) override;

    // "/getmatchdata/bl1/2024/1": yes. "/../x", "//evil.example", "/a?b", "/a%2e": no.
    [[nodiscard]] static bool isSafePath(std::string_view path);

    static void realSleep(std::chrono::milliseconds duration);

private:
    void resetConnection();

    HttpClientConfig config_;
    RetryPolicy retry_;
    Sleep sleep_;
    trantor::EventLoopThread loopThread_{"http-client"};
    drogon::HttpClientPtr client_;  // declared AFTER the loop: destroyed before it
};

}  // namespace matchday::importer
