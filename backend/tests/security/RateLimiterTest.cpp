#include <gtest/gtest.h>

#include <chrono>
#include <string>

#include "security/RateLimiter.hpp"

namespace matchday::security {
namespace {

using namespace std::chrono_literals;

// A clock the test controls: no sleeping, fully deterministic
class FakeClock {
public:
    [[nodiscard]] RateLimiter::Clock::time_point now() const {
        return now_;
    }
    void advance(std::chrono::seconds by) {
        now_ += by;
    }
    [[nodiscard]] RateLimiter::Now function() {
        return [this] { return now(); };
    }

private:
    RateLimiter::Clock::time_point now_;
};

TEST(RateLimiter, AllowsUpToTheLimitThenBlocks) {
    FakeClock clock;
    RateLimiter limiter(5, 60s, clock.function());

    for (int i = 0; i < 5; ++i) {
        EXPECT_FALSE(limiter.retryAfter("ip|anna").has_value()) << "attempt " << i;
        limiter.recordFailure("ip|anna");
    }
    EXPECT_TRUE(limiter.retryAfter("ip|anna").has_value());
}

TEST(RateLimiter, RetryAfterCountsDownAndRoundsUp) {
    FakeClock clock;
    RateLimiter limiter(2, 60s, clock.function());
    limiter.recordFailure("k");
    limiter.recordFailure("k");

    EXPECT_EQ(limiter.retryAfter("k"), 60s);
    clock.advance(45s);
    EXPECT_EQ(limiter.retryAfter("k"), 15s);
}

TEST(RateLimiter, NewWindowStartsFresh) {
    FakeClock clock;
    RateLimiter limiter(2, 60s, clock.function());
    limiter.recordFailure("k");
    limiter.recordFailure("k");
    ASSERT_TRUE(limiter.retryAfter("k").has_value());

    clock.advance(60s);

    EXPECT_FALSE(limiter.retryAfter("k").has_value());
    limiter.recordFailure("k");
    EXPECT_FALSE(limiter.retryAfter("k").has_value());  // 1 of 2 in the new window
}

TEST(RateLimiter, KeysAreIndependent) {
    FakeClock clock;
    RateLimiter limiter(1, 60s, clock.function());
    limiter.recordFailure("ip|anna");

    EXPECT_TRUE(limiter.retryAfter("ip|anna").has_value());
    EXPECT_FALSE(limiter.retryAfter("ip|ben").has_value());
}

TEST(RateLimiter, ResetForgetsTheKey) {
    FakeClock clock;
    RateLimiter limiter(1, 60s, clock.function());
    limiter.recordFailure("k");

    limiter.reset("k");

    EXPECT_FALSE(limiter.retryAfter("k").has_value());
}

}  // namespace
}  // namespace matchday::security
