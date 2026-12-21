#include <gtest/gtest.h>

#include <chrono>

#include "importer/RetryPolicy.hpp"

namespace matchday::importer {
namespace {

using namespace std::chrono_literals;

RetryConfig config(int maxAttempts, std::chrono::milliseconds baseDelay = 500ms,
                   std::chrono::milliseconds maxDelay = 8'000ms,
                   std::chrono::seconds maxRetryAfter = 60s) {
    RetryConfig c;
    c.maxAttempts = maxAttempts;
    c.baseDelay = baseDelay;
    c.maxDelay = maxDelay;
    c.maxRetryAfter = maxRetryAfter;
    return c;
}

RetryPolicy withJitter(double value, RetryConfig config = {}) {
    return RetryPolicy(config, [value] { return value; });
}

TEST(RetryPolicy, BackoffDoublesUntilTheCap) {
    const auto policy =
        withJitter(1.0, config(10, 500ms, 4'000ms));  // jitter at its top: exactly the cap
    EXPECT_EQ(policy.nextDelay(1), 500ms);
    EXPECT_EQ(policy.nextDelay(2), 1'000ms);
    EXPECT_EQ(policy.nextDelay(3), 2'000ms);
    EXPECT_EQ(policy.nextDelay(4), 4'000ms);
    EXPECT_EQ(policy.nextDelay(9), 4'000ms);  // capped, and no overflow on the way
}

TEST(RetryPolicy, JitterKeepsTheWaitBetweenHalfAndFullCap) {
    EXPECT_EQ(withJitter(0.0).nextDelay(2), 500ms);  // half of 1 s
    EXPECT_EQ(withJitter(0.5).nextDelay(2), 750ms);
    EXPECT_EQ(withJitter(1.0).nextDelay(2), 1'000ms);
    EXPECT_EQ(withJitter(7.0).nextDelay(2), 1'000ms);  // broken jitter source is clamped
}

TEST(RetryPolicy, RealJitterStaysInRange) {
    const RetryPolicy policy(config(5));
    for (int i = 0; i < 1'000; ++i) {
        const auto delay = policy.nextDelay(2);
        ASSERT_TRUE(delay);
        EXPECT_GE(*delay, 500ms);
        EXPECT_LE(*delay, 1'000ms);
    }
}

TEST(RetryPolicy, StopsAfterMaxAttempts) {
    const auto policy = withJitter(1.0, config(3));
    EXPECT_TRUE(policy.nextDelay(1));
    EXPECT_TRUE(policy.nextDelay(2));
    EXPECT_FALSE(policy.nextDelay(3));
    EXPECT_FALSE(policy.nextDelay(3, 1s));  // Retry-After does not buy extra attempts
}

TEST(RetryPolicy, ObeysRetryAfterUpToTheLimit) {
    const auto policy = withJitter(0.0, config(3, 500ms, 8'000ms, 60s));
    EXPECT_EQ(policy.nextDelay(1, 7s), 7'000ms);  // exactly what the server asked, no jitter
    EXPECT_EQ(policy.nextDelay(1, 60s), 60'000ms);
    EXPECT_FALSE(policy.nextDelay(1, 61s));  // too long: give up instead of hanging
}

TEST(RetryPolicy, RetryableStatuses) {
    for (const int status : {429, 500, 502, 503, 504}) {
        EXPECT_TRUE(RetryPolicy::isRetryableStatus(status)) << status;
    }
    for (const int status : {200, 301, 400, 401, 403, 404, 418, 501}) {
        EXPECT_FALSE(RetryPolicy::isRetryableStatus(status)) << status;
    }
}

TEST(RetryPolicy, ParsesRetryAfterSeconds) {
    EXPECT_EQ(RetryPolicy::parseRetryAfter("120"), 120s);
    EXPECT_EQ(RetryPolicy::parseRetryAfter(" 5 "), 5s);
    EXPECT_EQ(RetryPolicy::parseRetryAfter("0"), 0s);
}

TEST(RetryPolicy, IgnoresRetryAfterItCannotTrust) {
    for (const char* value :
         {"", "  ", "abc", "-1", "5s", "1.5", "9999999999", "Wed, 21 Oct 2026 07:28:00 GMT"}) {
        EXPECT_FALSE(RetryPolicy::parseRetryAfter(value)) << '"' << value << '"';
    }
}

}  // namespace
}  // namespace matchday::importer
