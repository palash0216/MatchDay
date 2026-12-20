#include "security/PasswordHasher.hpp"

#include <sodium.h>

#include <array>
#include <stdexcept>
#include <string>

namespace matchday::security {

namespace {

// sodium_init() must run once before any other libsodium call; it is thread-safe
// and returns 1 if already initialised.
void ensureSodiumInitialised() {
    static const bool initialised = [] { return sodium_init() >= 0; }();
    if (!initialised) {
        throw std::runtime_error("libsodium could not be initialised");
    }
}

constexpr std::size_t kMinPasswordLength = 12;
constexpr std::size_t kMaxPasswordLength = 256;

}  // namespace

PasswordHasher::PasswordHasher(HashCost cost)
    : opsLimit_(cost == HashCost::Interactive ? crypto_pwhash_OPSLIMIT_INTERACTIVE
                                              : crypto_pwhash_OPSLIMIT_MIN),
      memLimit_(cost == HashCost::Interactive ? crypto_pwhash_MEMLIMIT_INTERACTIVE
                                              : crypto_pwhash_MEMLIMIT_MIN) {
    ensureSodiumInitialised();
}

std::string PasswordHasher::hash(std::string_view password) const {
    if (password.empty()) {
        throw std::invalid_argument("Password must not be empty");
    }
    std::array<char, crypto_pwhash_STRBYTES> output{};
    // A fresh random salt is generated inside, every time
    if (crypto_pwhash_str(output.data(), password.data(), password.size(), opsLimit_, memLimit_) !=
        0) {
        throw std::runtime_error("Password hashing failed (out of memory?)");
    }
    return {output.data()};  // NUL-terminated string
}

// A member on purpose: callers use one hasher object for hash + verify, and a later
// "pepper" (extra server secret) would live in it
// NOLINTNEXTLINE(readability-convert-member-functions-to-static)
bool PasswordHasher::verify(std::string_view password, std::string_view storedHash) const {
    // libsodium needs a NUL-terminated string of at most STRBYTES - 1 characters
    if (storedHash.empty() || storedHash.size() >= crypto_pwhash_STRBYTES) {
        return false;
    }
    const std::string terminated(storedHash);
    // Constant-time comparison inside libsodium
    return crypto_pwhash_str_verify(terminated.c_str(), password.data(), password.size()) == 0;
}

bool PasswordHasher::needsRehash(std::string_view storedHash) const {
    if (storedHash.empty() || storedHash.size() >= crypto_pwhash_STRBYTES) {
        return true;
    }
    const std::string terminated(storedHash);
    // 0 = same parameters, 1 = different parameters, -1 = not an Argon2id hash
    return crypto_pwhash_str_needs_rehash(terminated.c_str(), opsLimit_, memLimit_) != 0;
}

std::optional<std::string> checkPasswordPolicy(std::string_view password) {
    if (password.size() < kMinPasswordLength) {
        return "Password must have at least " + std::to_string(kMinPasswordLength) + " characters.";
    }
    if (password.size() > kMaxPasswordLength) {
        // Hashing is expensive by design; huge inputs would be a cheap DoS
        return "Password must have at most " + std::to_string(kMaxPasswordLength) + " characters.";
    }
    if (password.find_first_not_of(' ') == std::string_view::npos) {
        return "Password must not consist of spaces only.";
    }
    return std::nullopt;
}

}  // namespace matchday::security
