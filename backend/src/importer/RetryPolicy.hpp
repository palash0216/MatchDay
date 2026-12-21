#pragma once

#include <chrono>
#include <functional>
#include <optional>
#include <string_view>

namespace matchday::importer {

struct RetryConfig {
    int maxAttempts = 3;                        // first try + 2 retries
    std::chrono::milliseconds baseDelay{500};   // before the 1st retry (grows x2)
    std::chrono::milliseconds maxDelay{8'000};  // backoff never waits longer
    std::chrono::seconds maxRetryAfter{60};     // server asks for more -> give up
};

// Decides WHETHER and HOW LONG to wait before the next attempt.
//
// Pure logic, no sleeping, no network: the random part (jitter) is injected, so tests
// are exact. Used by SafeHttpClient.
//
//   exponential backoff:  500 ms, 1 s, 2 s, 4 s, ... capped at maxDelay
//   jitter:               each wait is random in [cap/2, cap], so many clients that
//                         failed together do not all retry at the same moment
//   Retry-After:          if the server says how long to wait (429/503), obey it,
//                         unless it is longer than maxRetryAfter -> give up instead
class RetryPolicy {
public:
    using Jitter = std::function<double()>;  // returns a value in [0, 1)

    explicit RetryPolicy(RetryConfig config, Jitter jitter = randomJitter);

    // After `failedAttempts` failed tries: wait this long, or std::nullopt = stop.
    [[nodiscard]] std::optional<std::chrono::milliseconds> nextDelay(
        int failedAttempts, std::optional<std::chrono::seconds> retryAfter = std::nullopt) const;

    [[nodiscard]] const RetryConfig& config() const {
        return config_;
    }

    // 429 Too Many Requests and temporary server errors are worth another try;
    // everything else (400, 404, 301, ...) will fail the same way again.
    [[nodiscard]] static bool isRetryableStatus(int status);

    // "Retry-After: 120" -> 120 s. The HTTP-date form and anything odd -> std::nullopt
    // (the caller then falls back to normal backoff).
    [[nodiscard]] static std::optional<std::chrono::seconds> parseRetryAfter(
        std::string_view value);

    [[nodiscard]] static double randomJitter();

private:
    RetryConfig config_;
    Jitter jitter_;
};

}  // namespace matchday::importer
