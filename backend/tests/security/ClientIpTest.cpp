#include <gtest/gtest.h>

#include <stdexcept>

#include "security/ClientIp.hpp"

namespace matchday::security {
namespace {

TEST(IpRangeTest, MatchesAddressesInsideTheRange) {
    const auto docker = IpRange::parse("172.16.0.0/12");
    EXPECT_TRUE(docker.contains("172.16.0.1"));
    EXPECT_TRUE(docker.contains("172.31.255.255"));
    EXPECT_FALSE(docker.contains("172.32.0.1"));
    EXPECT_FALSE(docker.contains("10.0.0.1"));
}

TEST(IpRangeTest, ASingleAddressIsAnExactMatch) {
    const auto one = IpRange::parse("10.0.0.5");
    EXPECT_TRUE(one.contains("10.0.0.5"));
    EXPECT_FALSE(one.contains("10.0.0.6"));
}

TEST(IpRangeTest, WorksForIpv6AndIpv4MappedAddresses) {
    const auto local = IpRange::parse("fd00::/8");
    EXPECT_TRUE(local.contains("fd12:3456::1"));
    EXPECT_FALSE(local.contains("2001:db8::1"));
    // A dual-stack socket reports IPv4 clients as ::ffff:a.b.c.d
    EXPECT_TRUE(IpRange::parse("10.0.0.0/8").contains("::ffff:10.1.2.3"));
    EXPECT_TRUE(IpRange::parse("::1").contains("::1"));
}

TEST(IpRangeTest, RejectsAnythingThatIsNotARange) {
    for (const auto* bad : {"", "localhost", "10.0.0.0/33", "10.0.0.0/", "10.0.0.0/-1",
                            "10.0.0.0/8x", "fd00::/129", "300.1.1.1", "10.0.0.1 10.0.0.2"}) {
        EXPECT_THROW((void)IpRange::parse(bad), std::invalid_argument) << bad;
    }
}

TEST(IpRangeTest, NeverMatchesGarbage) {
    EXPECT_FALSE(IpRange::parse("0.0.0.0/0").contains("not-an-ip"));
    EXPECT_FALSE(IpRange::parse("0.0.0.0/0").contains(""));
}

TEST(TrustedProxiesTest, ParsesACommaSeparatedList) {
    const auto proxies = TrustedProxies::parse(" 172.18.0.0/16 , 10.0.0.5,fd00::/8 ");
    EXPECT_TRUE(proxies.contains("172.18.0.3"));
    EXPECT_TRUE(proxies.contains("10.0.0.5"));
    EXPECT_TRUE(proxies.contains("fd00::7"));
    EXPECT_FALSE(proxies.contains("192.168.1.1"));
}

TEST(TrustedProxiesTest, EmptyTextMeansNoTrustedProxies) {
    EXPECT_TRUE(TrustedProxies::parse("").empty());
    EXPECT_TRUE(TrustedProxies::parse("  ").empty());
    EXPECT_FALSE(TrustedProxies::parse("").contains("127.0.0.1"));
}

// A typo must stop the server instead of silently trusting nobody (or everybody)
TEST(TrustedProxiesTest, ABadEntryIsAnError) {
    EXPECT_THROW((void)TrustedProxies::parse("172.18.0.0/16,docker"), std::invalid_argument);
    EXPECT_THROW((void)TrustedProxies::parse("10.0.0.1,,10.0.0.2"), std::invalid_argument);
}

class ResolveClientIpTest : public ::testing::Test {
protected:
    TrustedProxies proxy_ = TrustedProxies::parse("172.18.0.0/16");
};

TEST_F(ResolveClientIpTest, WithoutTrustedProxiesTheHeaderIsIgnored) {
    EXPECT_EQ(resolveClientIp("1.2.3.4", "6.6.6.6", TrustedProxies{}), "1.2.3.4");
}

// An attacker talking to us directly cannot choose their address
TEST_F(ResolveClientIpTest, AnUntrustedPeerCannotSetItsAddress) {
    EXPECT_EQ(resolveClientIp("1.2.3.4", "6.6.6.6", proxy_), "1.2.3.4");
}

TEST_F(ResolveClientIpTest, BehindTheProxyTheForwardedAddressIsTheClient) {
    EXPECT_EQ(resolveClientIp("172.18.0.2", "1.2.3.4", proxy_), "1.2.3.4");
}

// The client sent "X-Forwarded-For: 6.6.6.6"; our proxy APPENDED the real address
TEST_F(ResolveClientIpTest, AddressesTheClientInventedAreIgnored) {
    EXPECT_EQ(resolveClientIp("172.18.0.2", "6.6.6.6, 1.2.3.4", proxy_), "1.2.3.4");
}

TEST_F(ResolveClientIpTest, SeveralTrustedProxiesAreSkipped) {
    EXPECT_EQ(resolveClientIp("172.18.0.2", "1.2.3.4, 172.18.0.9, 172.18.0.7", proxy_), "1.2.3.4");
}

TEST_F(ResolveClientIpTest, MissingOrBrokenHeaderFallsBackToThePeer) {
    EXPECT_EQ(resolveClientIp("172.18.0.2", "", proxy_), "172.18.0.2");
    EXPECT_EQ(resolveClientIp("172.18.0.2", "unknown", proxy_), "172.18.0.2");
    EXPECT_EQ(resolveClientIp("172.18.0.2", "1.2.3.4, ", proxy_), "172.18.0.2");
    EXPECT_EQ(resolveClientIp("172.18.0.2", "172.18.0.9", proxy_), "172.18.0.2");
}

// The Compose stack (#101): requests from the host reach nginx from the proxy network's
// GATEWAY. Trusting the whole network would make the gateway a "proxy" and let every
// client choose its address; trusting only nginx's own address keeps it honest.
TEST(ResolveClientIpComposeTest, TrustOnlyTheProxyNotItsWholeNetwork) {
    const auto* const viaNginx = "6.6.6.1, 10.250.250.1";  // invented, then the gateway
    EXPECT_EQ(resolveClientIp("10.250.250.10", viaNginx, TrustedProxies::parse("10.250.250.10")),
              "10.250.250.1");
    EXPECT_EQ(resolveClientIp("10.250.250.10", viaNginx, TrustedProxies::parse("10.250.250.0/24")),
              "6.6.6.1")
        << "documents the trap: with the whole subnet trusted, the client picks its address";
}

TEST_F(ResolveClientIpTest, SpacesAroundEntriesDoNotMatter) {
    EXPECT_EQ(resolveClientIp("172.18.0.2", "  1.2.3.4 ,172.18.0.9 ", proxy_), "1.2.3.4");
}

}  // namespace
}  // namespace matchday::security
