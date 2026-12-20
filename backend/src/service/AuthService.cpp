#include "service/AuthService.hpp"

#include <algorithm>
#include <cctype>
#include <utility>

namespace matchday::service {

namespace {

std::string lowercase(std::string text) {
    std::ranges::transform(text, text.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

}  // namespace

AuthService::AuthService(std::shared_ptr<repository::UserRepository> users,
                         std::shared_ptr<const security::PasswordHasher> hasher,
                         std::shared_ptr<const security::TokenService> tokens,
                         trantor::EventLoop* hashingLoop, LoginLimits limits)
    : users_(std::move(users)),
      hasher_(std::move(hasher)),
      tokens_(std::move(tokens)),
      hashingLoop_(hashingLoop),
      // Same algorithm and cost as real hashes, so checking it takes as long
      dummyHash_(hasher_->hash("dummy password, never matches anything")),
      perAccount_(
          std::make_shared<security::RateLimiter>(limits.failuresPerAccount, limits.window)),
      perIp_(std::make_shared<security::RateLimiter>(limits.failuresPerIp, limits.window)) {}

drogon::Task<LoginResult> AuthService::login(LoginAttempt attempt) const {
    const auto accountKey = attempt.clientIp + "|" + lowercase(attempt.email);
    const auto ipKey = attempt.clientIp;

    // 1. Rate limit first: a blocked attempt costs no database query and no hashing
    const auto waitAccount = perAccount_->retryAfter(accountKey);
    const auto waitIp = perIp_->retryAfter(ipKey);
    if (waitAccount || waitIp) {
        co_return TooManyAttempts{std::max(waitAccount.value_or(std::chrono::seconds{0}),
                                           waitIp.value_or(std::chrono::seconds{0}))};
    }

    // 2. Look up the user. For an UNKNOWN email we still verify — against a dummy
    //    hash — so the response takes ~67 ms either way. Without that, "unknown"
    //    would answer in 1 ms and reveal which emails have an account (timing attack).
    const auto user = co_await users_->findByEmail(attempt.email);
    const std::string& hash = user ? user->passwordHash : dummyHash_;

    bool valid = false;
    auto* const ioLoop = trantor::EventLoop::getEventLoopOfCurrentThread();
    co_await drogon::queueInLoopCoro(
        hashingLoop_, [&] { valid = hasher_->verify(attempt.password, hash); }, ioLoop);

    if (!user || !valid) {
        perAccount_->recordFailure(accountKey);
        perIp_->recordFailure(ipKey);
        co_return InvalidCredentials{};
    }
    perAccount_->reset(accountKey);  // the IP counter keeps counting other failures
    co_return tokens_->issue(user->id, user->roles);
}

void AuthService::resetRateLimits() const {
    perAccount_->clear();
    perIp_->clear();
}

}  // namespace matchday::service
