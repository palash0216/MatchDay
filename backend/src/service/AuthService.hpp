#pragma once

#include <drogon/utils/coroutine.h>
#include <trantor/net/EventLoop.h>

#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <variant>

#include "repository/UserRepository.hpp"
#include "security/PasswordHasher.hpp"
#include "security/RateLimiter.hpp"
#include "security/TokenService.hpp"

namespace matchday::service {

// One login attempt. Named fields: email and password cannot be swapped by accident.
struct LoginAttempt {
    std::string email;
    std::string password;
    std::string clientIp;
};

struct InvalidCredentials {};
struct TooManyAttempts {
    std::chrono::seconds retryAfter;
};
using LoginResult = std::variant<security::IssuedToken, InvalidCredentials, TooManyAttempts>;

struct LoginLimits {
    std::size_t failuresPerAccount = 5;  // per (IP, email): slows down guessing one password
    std::size_t failuresPerIp = 20;      // per IP over all emails: slows down "password spraying"
    std::chrono::seconds window{60};
};

class AuthService {
public:
    // `hashingLoop`: a separate thread for Argon2 (~67 ms of CPU per check) — it must
    // not block a Drogon I/O thread, same reason as for the simulator.
    AuthService(std::shared_ptr<repository::UserRepository> users,
                std::shared_ptr<const security::PasswordHasher> hasher,
                std::shared_ptr<const security::TokenService> tokens,
                trantor::EventLoop* hashingLoop, LoginLimits limits = {});

    // Token, InvalidCredentials (same for unknown email and wrong password — same
    // answer AND about the same time), or TooManyAttempts (checked BEFORE hashing,
    // so a flood of attempts cannot make the server burn CPU)
    [[nodiscard]] drogon::Task<LoginResult> login(LoginAttempt attempt) const;

    void resetRateLimits() const;  // tests

private:
    std::shared_ptr<repository::UserRepository> users_;
    std::shared_ptr<const security::PasswordHasher> hasher_;
    std::shared_ptr<const security::TokenService> tokens_;
    trantor::EventLoop* hashingLoop_;
    std::string dummyHash_;  // verified when the email is unknown (timing)
    std::shared_ptr<security::RateLimiter> perAccount_;
    std::shared_ptr<security::RateLimiter> perIp_;
};

}  // namespace matchday::service
