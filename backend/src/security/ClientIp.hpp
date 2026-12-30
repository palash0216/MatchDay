#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace matchday::security {

// An IP address range, e.g. 172.16.0.0/12 or fd00::/8. A single address is a /32 (/128).
// IPv4 is stored as IPv4-mapped IPv6 (::ffff:a.b.c.d), so one comparison covers both.
class IpRange {
public:
    // Throws std::invalid_argument for anything that is not an address or a range
    static IpRange parse(std::string_view text);

    [[nodiscard]] bool contains(std::string_view ip) const;

private:
    std::array<std::uint8_t, 16> network_{};
    int prefixLength_ = 128;
};

// The reverse proxies whose X-Forwarded-For header we believe.
//
// Behind a proxy every request comes from the PROXY's address; the real client is only
// named in X-Forwarded-For. But anyone can send that header, so it is used only when
// the request really comes from one of these proxies. Default: none (header ignored).
class TrustedProxies {
public:
    TrustedProxies() = default;

    // Comma-separated, e.g. "172.18.0.0/16, 10.0.0.5" (MATCHDAY_TRUSTED_PROXIES).
    // Empty text = no trusted proxies. Throws std::invalid_argument on a bad entry:
    // a typo here must stop the server, not silently trust nobody (or everybody).
    static TrustedProxies parse(std::string_view commaSeparated);

    [[nodiscard]] bool contains(std::string_view ip) const;
    [[nodiscard]] bool empty() const {
        return ranges_.empty();
    }

private:
    std::vector<IpRange> ranges_;
};

// The client's address for rate limiting and logs.
//
//   peer not a trusted proxy  -> the peer (X-Forwarded-For is ignored: anyone can send it)
//   peer is a trusted proxy   -> walk X-Forwarded-For from RIGHT to left, skip trusted
//                                proxies, take the first address that is not one
//
// Right to left, because each proxy APPENDS the address it received the request from.
// Entries further left were written by the client itself and may be invented: with
// "X-Forwarded-For: 6.6.6.6" sent by an attacker at 1.2.3.4, our proxy forwards
// "6.6.6.6, 1.2.3.4" and the result is 1.2.3.4 — the attacker cannot pick an address.
// A malformed entry where a real address must be means a misconfigured proxy: the
// peer is returned (safe, never an address someone chose).
std::string resolveClientIp(std::string_view peerIp, std::string_view forwardedFor,
                            const TrustedProxies& trusted);

}  // namespace matchday::security
