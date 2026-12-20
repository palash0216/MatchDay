#include "security/RateLimiter.hpp"

#include <utility>

namespace matchday::security {

namespace {
// Above this many keys, expired ones are removed, so an attacker cycling through
// millions of fake emails cannot make the map grow forever
constexpr std::size_t kPurgeThreshold = 10'000;
}  // namespace

RateLimiter::RateLimiter(std::size_t maxFailures, std::chrono::seconds window, Now now)
    : maxFailures_(maxFailures), window_(window), now_(std::move(now)) {}

std::optional<std::chrono::seconds> RateLimiter::retryAfter(const std::string& key) {
    const std::scoped_lock lock(mutex_);
    const auto it = entries_.find(key);
    if (it == entries_.end()) {
        return std::nullopt;
    }
    const auto now = now_();
    const auto windowEnd = it->second.windowStart + window_;
    if (now >= windowEnd) {
        entries_.erase(it);  // window over: start fresh
        return std::nullopt;
    }
    if (it->second.failures < maxFailures_) {
        return std::nullopt;
    }
    // Round UP: "retry after 0 seconds" would invite an immediate retry
    const auto remaining = std::chrono::ceil<std::chrono::seconds>(windowEnd - now);
    return remaining;
}

void RateLimiter::recordFailure(const std::string& key) {
    const std::scoped_lock lock(mutex_);
    const auto now = now_();
    if (entries_.size() > kPurgeThreshold) {
        purgeExpired(now);
    }
    auto [it, inserted] = entries_.try_emplace(key, Entry{.failures = 0, .windowStart = now});
    if (!inserted && now >= it->second.windowStart + window_) {
        it->second = Entry{.failures = 0, .windowStart = now};
    }
    ++it->second.failures;
}

void RateLimiter::reset(const std::string& key) {
    const std::scoped_lock lock(mutex_);
    entries_.erase(key);
}

void RateLimiter::clear() {
    const std::scoped_lock lock(mutex_);
    entries_.clear();
}

void RateLimiter::purgeExpired(Clock::time_point now) {
    std::erase_if(entries_,
                  [&](const auto& entry) { return now >= entry.second.windowStart + window_; });
}

}  // namespace matchday::security
