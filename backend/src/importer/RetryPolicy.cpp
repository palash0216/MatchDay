#include "importer/RetryPolicy.hpp"

#include <algorithm>
#include <charconv>
#include <random>
#include <utility>

namespace matchday::importer {

RetryPolicy::RetryPolicy(RetryConfig config, Jitter jitter)
    : config_(config), jitter_(std::move(jitter)) {}

std::optional<std::chrono::milliseconds> RetryPolicy::nextDelay(
    int failedAttempts, std::optional<std::chrono::seconds> retryAfter) const {
    if (failedAttempts >= config_.maxAttempts) {
        return std::nullopt;  // out of attempts
    }
    if (retryAfter) {
        if (*retryAfter > config_.maxRetryAfter) {
            return std::nullopt;  // "come back in an hour": not worth blocking an import
        }
        return std::chrono::duration_cast<std::chrono::milliseconds>(*retryAfter);
    }
    // base * 2^(n-1), computed step by step so it can never overflow
    auto cap = config_.baseDelay;
    for (int i = 1; i < failedAttempts && cap < config_.maxDelay; ++i) {
        cap *= 2;
    }
    cap = std::min(cap, config_.maxDelay);
    const double factor = 0.5 + (0.5 * std::clamp(jitter_(), 0.0, 1.0));
    return std::chrono::milliseconds(
        static_cast<std::chrono::milliseconds::rep>(static_cast<double>(cap.count()) * factor));
}

bool RetryPolicy::isRetryableStatus(int status) {
    return status == 429 || status == 500 || status == 502 || status == 503 || status == 504;
}

std::optional<std::chrono::seconds> RetryPolicy::parseRetryAfter(std::string_view value) {
    while (!value.empty() && value.front() == ' ') {
        value.remove_prefix(1);
    }
    while (!value.empty() && value.back() == ' ') {
        value.remove_suffix(1);
    }
    if (value.empty() || value.size() > 9) {  // > 9 digits: nonsense, and avoids overflow
        return std::nullopt;
    }
    long long seconds = 0;
    const auto* end = value.data() + value.size();
    const auto [ptr, ec] = std::from_chars(value.data(), end, seconds);
    if (ec != std::errc{} || ptr != end || seconds < 0) {
        return std::nullopt;  // "Wed, 21 Oct 2026 07:28:00 GMT", "-1", "5s", ...
    }
    return std::chrono::seconds(seconds);
}

double RetryPolicy::randomJitter() {
    thread_local std::mt19937 engine{std::random_device{}()};
    thread_local std::uniform_real_distribution<double> distribution{0.0, 1.0};
    return distribution(engine);
}

}  // namespace matchday::importer
