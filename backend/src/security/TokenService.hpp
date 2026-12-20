#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "security/Role.hpp"

namespace matchday::security {

// What a verified token tells us
struct TokenClaims {
    std::int64_t userId = 0;
    std::vector<Role> roles;
    std::chrono::system_clock::time_point expiresAt;
};

struct IssuedToken {
    std::string token;
    std::chrono::seconds expiresIn{0};
};

// JSON Web Tokens, signed with HMAC-SHA256 (HS256) and a server secret.
//
//   header.payload.signature        (each part base64url-encoded)
//   {"alg":"HS256","typ":"JWT"} . {"iss":"matchday","sub":"7","roles":["ADMIN"],
//                                  "iat":…,"exp":…} . HMAC(secret, header.payload)
//
// Anyone can READ a token (it is only encoded, not encrypted) — never put secrets
// in it. Only someone with the secret can CREATE a valid one, so changing a single
// character of the payload breaks the signature.
class TokenService {
public:
    static constexpr std::string_view kIssuer = "matchday";
    static constexpr std::size_t kMinSecretBytes = 32;  // 256 bits, the HS256 key size

    // Throws std::invalid_argument if the secret is shorter than kMinSecretBytes.
    explicit TokenService(std::string secret,
                          std::chrono::seconds lifetime = std::chrono::hours(1));

    [[nodiscard]] IssuedToken issue(std::int64_t userId, const std::vector<Role>& roles) const;

    // std::nullopt for ANY problem: malformed, wrong signature, other algorithm
    // (including "none"), wrong issuer, expired, missing or invalid claims.
    // Never throws — a bad token from a client must not crash a request.
    [[nodiscard]] std::optional<TokenClaims> verify(std::string_view token) const;

private:
    std::string secret_;
    std::chrono::seconds lifetime_;
};

}  // namespace matchday::security
