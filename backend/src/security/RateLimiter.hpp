#pragma once

#include <chrono>
#include <cstddef>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>

namespace matchday::security {

// Counts FAILED attempts per key in a fixed time window, e.g. "5 per minute".
//
//   retryAfter(key)    -> std::nullopt if allowed, otherwise how long to wait
//   recordFailure(key) -> one more failed attempt
//   reset(key)         -> forget the key (after a successful login)
//
// In memory, per server instance: enough for one backend. With several instances
// (Phase 12) the counters would move to a shared store such as Redis.
// Thread-safe: Drogon calls it from several I/O threads.
class RateLimiter {
public:
    using Clock = std::chrono::steady_clock;
    using Now = std::function<Clock::time_point()>;

    RateLimiter(std::size_t maxFailures, std::chrono::seconds window, Now now = Clock::now);

    [[nodiscard]] std::optional<std::chrono::seconds> retryAfter(const std::string& key);
    void recordFailure(const std::string& key);
    void reset(const std::string& key);
    void clear();  // tests only: start every test with fresh counters

private:
    struct Entry {
        std::size_t failures = 0;
        Clock::time_point windowStart;
    };
    void purgeExpired(Clock::time_point now);  // caller holds the mutex

    std::size_t maxFailures_;
    std::chrono::seconds window_;
    Now now_;
    std::mutex mutex_;
    std::unordered_map<std::string, Entry> entries_;
};

}  // namespace matchday::security
