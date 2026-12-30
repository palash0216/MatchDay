#include "security/TokenService.hpp"

// jsoncpp adapter: the JSON library Drogon already uses. (vcpkg builds jwt-cpp
// without its bundled picojson, so a JSON "traits" choice is required anyway.)
#include <jwt-cpp/traits/open-source-parsers-jsoncpp/defaults.h>

#include <charconv>
#include <exception>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

namespace matchday::security {

TokenService::TokenService(std::string secret, std::chrono::seconds lifetime)
    : secret_(std::move(secret)), lifetime_(lifetime) {
    if (secret_.size() < kMinSecretBytes) {
        throw std::invalid_argument("JWT secret must be at least " +
                                    std::to_string(kMinSecretBytes) + " bytes long");
    }
    // The placeholder from .env.example is long enough, and public on GitHub: with it,
    // anyone could sign their own ADMIN token. Copying .env.example and forgetting to
    // edit it must stop the server, not run it with a known secret.
    if (secret_.find("change-me") != std::string::npos) {
        throw std::invalid_argument(
            "JWT secret is still the placeholder from .env.example: generate one with "
            "openssl rand -base64 48");
    }
}

IssuedToken TokenService::issue(std::int64_t userId, const std::vector<Role>& roles) const {
    // Built as a jsoncpp array explicitly: an EMPTY list made from iterators becomes
    // jsoncpp's null value, not [] — and then a user without roles could not log in
    // (found by AuthorizationApiTest.UserWithoutRolesIs403)
    Json::Value roleNames(Json::arrayValue);
    for (const auto role : roles) {
        roleNames.append(std::string(toString(role)));
    }
    const auto now = std::chrono::system_clock::now();

    auto token = jwt::create()
                     .set_type("JWT")
                     .set_issuer(std::string(kIssuer))
                     .set_subject(std::to_string(userId))
                     .set_issued_at(now)
                     .set_expires_at(now + lifetime_)
                     .set_payload_claim("roles", jwt::claim(roleNames))
                     .sign(jwt::algorithm::hs256{secret_});
    return {.token = std::move(token), .expiresIn = lifetime_};
}

std::optional<TokenClaims> TokenService::verify(std::string_view token) const {
    try {
        const auto decoded = jwt::decode(std::string(token));

        // allow_algorithm: ONLY HS256 with our secret. A token that says
        // "alg":"none" (no signature) or any other algorithm is rejected — the
        // classic JWT attack is a server that trusts the alg field of the token.
        jwt::verify()
            .allow_algorithm(jwt::algorithm::hs256{secret_})
            .with_issuer(std::string(kIssuer))
            .verify(decoded);  // also checks exp (and nbf/iat if present)

        if (!decoded.has_expires_at() || !decoded.has_subject()) {
            return std::nullopt;  // our tokens always have both
        }
        const auto subject = decoded.get_subject();
        TokenClaims claims{.userId = 0, .roles = {}, .expiresAt = decoded.get_expires_at()};
        const char* const first = std::to_address(subject.cbegin());
        const char* const last = std::to_address(subject.cend());
        const auto [end, error] = std::from_chars(first, last, claims.userId);
        if (error != std::errc{} || end != last || claims.userId <= 0) {
            return std::nullopt;
        }

        // Roles in the token are informational (authorization re-reads them from the
        // database), so a missing or non-list "roles" claim just means "no roles"
        if (decoded.has_payload_claim("roles") &&
            decoded.get_payload_claim("roles").get_type() == jwt::json::type::array) {
            for (const auto& value : decoded.get_payload_claim("roles").as_array()) {
                if (const auto role = parseRole(value.asString())) {
                    claims.roles.push_back(*role);
                }
            }
        }
        return claims;
    } catch (const std::exception&) {
        return std::nullopt;  // malformed, bad signature, expired, wrong type, ...
    }
}

}  // namespace matchday::security
