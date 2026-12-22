#include <gtest/gtest.h>
#include <json/json.h>

#include <iostream>
#include <memory>
#include <sstream>
#include <string>

#include "importer/OpenLigaDbSource.hpp"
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

// The smoke test of the whole adapter: the real full season through HTTP client and
// parser. Prints what was skipped, so changes on OpenLigaDB's side become visible.
TEST(LiveOpenLigaDb, TheWholeSeasonParses) {
    SafeHttpClient client{HttpClientConfig{}};
    OpenLigaDbSource source(client);
    const auto season = source.fetchSeason("bl1", 2024);
    EXPECT_EQ(season.teams.size(), 18U);
    EXPECT_EQ(season.matches.size(), 306U);  // 18 teams, 34 matchdays, 9 matches each
    std::size_t complete = 0;
    std::size_t goals = 0;
    for (const auto& match : season.matches) {
        complete += match.goalsComplete ? 1 : 0;
        goals += match.goals.size();
    }
    std::cout << "  " << season.matches.size() << " matches, " << complete
              << " with complete goal lists, " << goals << " goals, " << season.issues.size()
              << " issues:\n";
    for (const auto& issue : season.issues) {
        std::cout << "    " << issue.externalId << ": " << issue.reason << '\n';
    }
    // First real import (#78): 291 complete. Sorting + ignoring disallowed entries (#79)
    // must not make it worse; OpenLigaDB filling in missing scorers can make it better.
    EXPECT_GE(complete, 291U);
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
