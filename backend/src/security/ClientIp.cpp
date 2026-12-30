#include "security/ClientIp.hpp"

#include <arpa/inet.h>

#include <algorithm>
#include <charconv>
#include <ranges>
#include <stdexcept>

namespace matchday::security {

namespace {

using Address = std::array<std::uint8_t, 16>;

constexpr int kIpv4Bits = 32;
constexpr int kIpv6Bits = 128;
constexpr int kMappedPrefixBits = 96;  // ::ffff:0:0/96 holds the IPv4 addresses
constexpr int kBitsPerByte = 8;
constexpr std::size_t kMaxAddressText = 45;  // longest IPv6 text form

std::string_view trim(std::string_view text) {
    const auto first = text.find_first_not_of(" \t");
    if (first == std::string_view::npos) {
        return {};
    }
    const auto last = text.find_last_not_of(" \t");
    return text.substr(first, last - first + 1);
}

// "10.0.0.1" or "fd00::1" (also "::ffff:10.0.0.1") -> 16 bytes; nullopt if neither
std::optional<Address> parseAddress(std::string_view text) {
    if (text.empty() || text.size() > kMaxAddressText) {
        return std::nullopt;
    }
    const std::string zeroTerminated(text);  // inet_pton needs a C string
    Address address{};
    std::array<std::uint8_t, 4> ipv4{};
    if (::inet_pton(AF_INET, zeroTerminated.c_str(), ipv4.data()) == 1) {
        // IPv4-mapped IPv6: 0…0 ffff a b c d
        address[10] = 0xff;
        address[11] = 0xff;
        std::ranges::copy(ipv4, address.begin() + 12);
        return address;
    }
    if (::inet_pton(AF_INET6, zeroTerminated.c_str(), address.data()) == 1) {
        return address;
    }
    return std::nullopt;
}

bool isMappedIpv4(const Address& address) {
    return std::all_of(address.begin(), address.begin() + 10, [](auto b) { return b == 0; }) &&
           address[10] == 0xff && address[11] == 0xff;
}

bool samePrefix(const Address& a, const Address& b, int bits) {
    const auto fullBytes = static_cast<std::size_t>(bits / kBitsPerByte);
    if (!std::equal(a.begin(), a.begin() + static_cast<std::ptrdiff_t>(fullBytes), b.begin())) {
        return false;
    }
    const int restBits = bits % kBitsPerByte;
    if (restBits == 0) {
        return true;
    }
    const auto mask = static_cast<std::uint8_t>(0xff << (kBitsPerByte - restBits));
    return (a.at(fullBytes) & mask) == (b.at(fullBytes) & mask);
}

}  // namespace

IpRange IpRange::parse(std::string_view text) {
    text = trim(text);
    const auto slash = text.find('/');
    const auto address = parseAddress(text.substr(0, slash));
    if (!address) {
        throw std::invalid_argument("not an IP address or range: '" + std::string(text) + "'");
    }
    const bool ipv4 =
        isMappedIpv4(*address) && text.substr(0, slash).find(':') == std::string_view::npos;
    const int maxBits = ipv4 ? kIpv4Bits : kIpv6Bits;

    int bits = maxBits;
    if (slash != std::string_view::npos) {
        const auto digits = text.substr(slash + 1);
        const auto* end = digits.data() + digits.size();
        const auto [rest, error] = std::from_chars(digits.data(), end, bits);
        if (digits.empty() || error != std::errc{} || rest != end || bits < 0 || bits > maxBits) {
            throw std::invalid_argument("bad prefix length in '" + std::string(text) + "'");
        }
    }

    IpRange range;
    range.network_ = *address;
    range.prefixLength_ = ipv4 ? kMappedPrefixBits + bits : bits;
    return range;
}

bool IpRange::contains(std::string_view ip) const {
    const auto address = parseAddress(trim(ip));
    return address && samePrefix(*address, network_, prefixLength_);
}

TrustedProxies TrustedProxies::parse(std::string_view commaSeparated) {
    TrustedProxies proxies;
    std::size_t start = 0;
    while (start <= commaSeparated.size()) {
        const auto end = std::min(commaSeparated.find(',', start), commaSeparated.size());
        const auto entry = trim(commaSeparated.substr(start, end - start));
        if (!entry.empty()) {
            proxies.ranges_.push_back(IpRange::parse(entry));
        } else if (end < commaSeparated.size()) {
            throw std::invalid_argument("empty entry in trusted proxy list");
        }
        start = end + 1;
    }
    return proxies;
}

bool TrustedProxies::contains(std::string_view ip) const {
    return std::ranges::any_of(ranges_, [ip](const IpRange& range) { return range.contains(ip); });
}

// Two string_views in a row: a swap would be caught by every test in ClientIpTest
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
std::string resolveClientIp(std::string_view peerIp, std::string_view forwardedFor,
                            const TrustedProxies& trusted) {
    if (!trusted.contains(peerIp)) {
        return std::string(peerIp);
    }
    std::vector<std::string_view> chain;
    std::size_t start = 0;
    while (start <= forwardedFor.size()) {
        const auto end = std::min(forwardedFor.find(',', start), forwardedFor.size());
        chain.push_back(trim(forwardedFor.substr(start, end - start)));
        start = end + 1;
    }
    // From the right: the last entry was appended by the proxy that talks to us
    for (const auto entry : std::views::reverse(chain)) {
        if (!parseAddress(entry)) {
            return std::string(peerIp);  // empty header or garbage: trust only the peer
        }
        if (!trusted.contains(entry)) {
            return std::string(entry);
        }
    }
    return std::string(peerIp);  // only proxies in the chain
}

}  // namespace matchday::security
