#include <gtest/gtest.h>
#include <json/json.h>

#include <iostream>
#include <memory>
#include <sstream>
#include <string>

#include "importer/SafeHttpClient.hpp"

// Talks to the REAL OpenLigaDB over HTTPS. Not registered with CTest on purpose:
// normal test runs must never depend on someone else's server being up.
// Run by hand:  ./build/debug/tests/matchday_live_tests
namespace matchday::importer {
namespace {

Json::Value parse(const std::string& body) {
    Json::Value root;
    std::string errors;
    std::istringstream stream(body);
    EXPECT_TRUE(Json::parseFromStream(Json::CharReaderBuilder{}, stream, &root, &errors)) << errors;
    return root;
}

TEST(LiveOpenLigaDb, FetchesTheBundesligaTeamsOverHttps) {
    SafeHttpClient client{HttpClientConfig{}};  // the real, fixed base URL
    const auto response = client.getJson("/getavailableteams/bl1/2024");
    const auto teams = parse(response.body);
    ASSERT_TRUE(teams.isArray());
    EXPECT_EQ(teams.size(), 18U);
    EXPECT_TRUE(teams[0].isMember("teamId"));
    std::cout << "  " << teams.size() << " teams, " << response.body.size() << " bytes, "
              << response.attempts << " attempt(s)\n";
}

TEST(LiveOpenLigaDb, FetchesOneMatchday) {
    SafeHttpClient client{HttpClientConfig{}};
    const auto matches = parse(client.getJson("/getmatchdata/bl1/2024/1").body);
    ASSERT_TRUE(matches.isArray());
    EXPECT_EQ(matches.size(), 9U);
    EXPECT_TRUE(matches[0].isMember("matchDateTimeUTC"));
}

TEST(LiveOpenLigaDb, UnknownLeagueGivesNoData) {
    SafeHttpClient client{HttpClientConfig{}};
    try {
        const auto body = client.getJson("/getmatchdata/zzz/2024").body;
        // OpenLigaDB answers 200 with an empty list for unknown leagues
        EXPECT_EQ(parse(body).size(), 0U) << body.substr(0, 200);
    } catch (const FetchError& e) {
        // ... or with an HTTP error status: also fine. A network error is NOT: then we
        // never talked to OpenLigaDB and this test proves nothing.
        EXPECT_EQ(e.kind(), FetchError::Kind::HttpStatus) << e.what();
        std::cout << "  unknown league -> " << e.what() << '\n';
    }
}

}  // namespace
}  // namespace matchday::importer
