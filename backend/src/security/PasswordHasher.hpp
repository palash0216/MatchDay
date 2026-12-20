#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace matchday::security {

// How expensive one hash is. Slow on purpose: an attacker who steals the database
// must pay this cost for EVERY guess, a user pays it once per login.
enum class HashCost : unsigned char {
    Interactive,  // production: libsodium "interactive" (Argon2id, 2 passes, 64 MiB)
    Fast,         // tests only: minimum cost, so hundreds of hashes take milliseconds
};

// Argon2id password hashing (libsodium crypto_pwhash_str).
// The result is ONE self-describing string, e.g.
//   $argon2id$v=19$m=65536,t=2,p=1$<salt>$<hash>
// algorithm, parameters and a random salt are inside it, so verify() needs
// nothing else, and old hashes keep working when the cost is raised later.
class PasswordHasher {
public:
    explicit PasswordHasher(HashCost cost = HashCost::Interactive);

    // Throws std::invalid_argument for an empty password, std::runtime_error if
    // libsodium fails (e.g. out of memory).
    [[nodiscard]] std::string hash(std::string_view password) const;

    // false for a wrong password AND for anything that is not a valid hash —
    // never throws, so a broken database row cannot crash a login.
    [[nodiscard]] bool verify(std::string_view password, std::string_view storedHash) const;

    // true if the stored hash was made with other (e.g. older, weaker) parameters
    // than this hasher uses -> re-hash it after the next successful login.
    [[nodiscard]] bool needsRehash(std::string_view storedHash) const;

private:
    unsigned long long opsLimit_;
    std::size_t memLimit_;
};

// Password rules (NIST SP 800-63B): long enough, not absurdly long, no forced mix
// of character classes. Returns an error message, or std::nullopt if acceptable.
[[nodiscard]] std::optional<std::string> checkPasswordPolicy(std::string_view password);

}  // namespace matchday::security
