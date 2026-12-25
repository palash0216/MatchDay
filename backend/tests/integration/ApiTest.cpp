// HTTP API tests (issue #54): the real server, started inside the test process,
// called over HTTP like any client. Replaces the manual curl checks.
#include <gtest/gtest.h>

#include <cstdint>
#include <string>

#include "ApiTestBase.hpp"

namespace matchday::testing {
namespace {

// ---------------------------------------------------------------- health

TEST_F(ApiTest, HealthIsUpWithVersion) {
    const auto response = api().get("/api/v1/health");

    EXPECT_EQ(response.status, 200);
    EXPECT_EQ(response.json["status"].asString(), "ok");
    EXPECT_FALSE(response.json["version"].asString().empty());
}

TEST_F(ApiTest, ReadinessReportsTheDatabase) {
    const auto response = api().get("/api/v1/health/ready");

    EXPECT_EQ(response.status, 200);
    EXPECT_EQ(response.json["database"].asString(), "up");
}

// ---------------------------------------------------------------- framework errors

TEST_F(ApiTest, UnknownUrlIsProblemJson) {
    expectProblem(api().get("/api/v1/does-not-exist"), 404);
}

TEST_F(ApiTest, WrongMethodIsProblemJson) {
    expectProblem(api().send(drogon::Delete, "/api/v1/clubs"), 405);
}

// ---------------------------------------------------------------- clubs

TEST_F(ApiTest, CreateClubReturns201WithLocation) {
    Json::Value body;
    body["name"] = "FC Carl Zeiss Jena";
    body["city"] = "Jena";

    const auto response = api().postJson("/api/v1/clubs", body, asAdmin());

    ASSERT_EQ(response.status, 201) << response.body;
    const auto id = response.json["id"].asInt64();
    EXPECT_GT(id, 0);
    EXPECT_EQ(response.location, "/api/v1/clubs/" + std::to_string(id));
    EXPECT_EQ(response.json["city"].asString(), "Jena");

    // The Location really points to the club
    const auto loaded = api().get(response.location);
    EXPECT_EQ(loaded.status, 200);
    EXPECT_EQ(loaded.json["name"].asString(), "FC Carl Zeiss Jena");
}

TEST_F(ApiTest, ClubWithoutCityHasNullCity) {
    Json::Value body;
    body["name"] = "FC Irgendwo";

    const auto response = api().postJson("/api/v1/clubs", body, asAdmin());

    ASSERT_EQ(response.status, 201);
    EXPECT_TRUE(response.json["city"].isNull());
}

TEST_F(ApiTest, DuplicateClubNameIs409) {
    Json::Value body;
    body["name"] = "SV Doppelt";
    ASSERT_EQ(api().postJson("/api/v1/clubs", body, asAdmin()).status, 201);

    expectProblem(api().postJson("/api/v1/clubs", body, asAdmin()), 409);
}

TEST_F(ApiTest, InvalidClubBodiesAre400) {
    expectProblem(api().post("/api/v1/clubs", "not json", asAdmin()), 400);
    expectProblem(api().post("/api/v1/clubs", R"({"name": ""})", asAdmin()), 400);
    expectProblem(api().post("/api/v1/clubs", R"({"name": 42})", asAdmin()), 400);
    expectProblem(api().post("/api/v1/clubs", R"({"city": "Weimar"})", asAdmin()), 400);
}

TEST_F(ApiTest, ClubIdMustBeValidAndExist) {
    expectProblem(api().get("/api/v1/clubs/abc"), 400);
    expectProblem(api().get("/api/v1/clubs/0"), 400);
    expectProblem(api().get("/api/v1/clubs/999999"), 404);
}

TEST_F(ApiTest, ClubListIsAJsonArray) {
    data().club("B-Club");
    data().club("A-Club");

    const auto response = api().get("/api/v1/clubs");

    ASSERT_EQ(response.status, 200);
    ASSERT_TRUE(response.json.isArray());
    ASSERT_EQ(response.json.size(), 2U);
    EXPECT_EQ(response.json[0]["name"].asString(), "A-Club");
}

// ---------------------------------------------------------------- fixtures

TEST_F(ApiTest, GenerateFixturesReturnsSummary) {
    const auto season = data().season({.teams = 6});
    Json::Value body;
    body["firstKickoff"] = "2026-08-08T15:00:00+02:00";
    body["daysBetweenMatchdays"] = 7;

    const auto response = api().postJson(seasonPath(season.seasonId, "/fixtures"), body, asAdmin());

    ASSERT_EQ(response.status, 201) << response.body;
    EXPECT_EQ(response.json["matchesCreated"].asInt(), 30);  // 6 * 5
    EXPECT_EQ(response.json["matchdays"].asInt(), 10);
    EXPECT_EQ(response.location, seasonPath(season.seasonId, "/matches"));
}

TEST_F(ApiTest, GenerateFixturesTwiceIs409) {
    const auto season = playedSeason();
    Json::Value body;
    body["firstKickoff"] = "2026-08-08T15:00:00+02:00";

    expectProblem(api().postJson(seasonPath(season.seasonId, "/fixtures"), body, asAdmin()), 409);
}

TEST_F(ApiTest, GenerateFixturesErrors) {
    const auto single = data().season({.teams = 1});
    Json::Value body;
    body["firstKickoff"] = "2026-08-08T15:00:00+02:00";

    expectProblem(api().postJson(seasonPath(999999, "/fixtures"), body, asAdmin()), 404);
    expectProblem(api().postJson(seasonPath(single.seasonId, "/fixtures"), body, asAdmin()), 422);
    expectProblem(api().post(seasonPath(single.seasonId, "/fixtures"), R"({})", asAdmin()), 400);
    expectProblem(api().post(seasonPath(single.seasonId, "/fixtures"),
                             R"({"firstKickoff": "tomorrow"})", asAdmin()),
                  400);
    expectProblem(api().post(seasonPath(single.seasonId, "/fixtures"),
                             R"({"firstKickoff": "2026-08-08T15:00:00+02:00",
                                 "daysBetweenMatchdays": 0})",
                             asAdmin()),
                  400);
}

// ---------------------------------------------------------------- standings, matches, scorers

TEST_F(ApiTest, StandingsReflectPlayedMatches) {
    const auto season = playedSeason(4);

    const auto response = api().get(seasonPath(season.seasonId, "/standings"));

    ASSERT_EQ(response.status, 200);
    ASSERT_EQ(response.json.size(), 4U);
    // Matchday 1: two home wins -> two teams with 3 points on top
    EXPECT_EQ(response.json[0]["points"].asInt(), 3);
    EXPECT_EQ(response.json[1]["points"].asInt(), 3);
    EXPECT_EQ(response.json[2]["points"].asInt(), 0);
    EXPECT_EQ(response.json[0]["position"].asInt(), 1);
    EXPECT_EQ(response.json[0]["goalDifference"].asInt(), 1);
}

TEST_F(ApiTest, StandingsOfUnknownSeasonIs404) {
    expectProblem(api().get(seasonPath(999999, "/standings")), 404);
}

TEST_F(ApiTest, MatchesArePaginated) {
    const auto season = playedSeason(4);  // 12 matches

    const auto page = api().get(seasonPath(season.seasonId, "/matches?limit=5&offset=10"));

    ASSERT_EQ(page.status, 200) << page.body;
    EXPECT_EQ(page.json["items"].size(), 2U);
    EXPECT_EQ(page.json["page"]["total"].asInt(), 12);
    EXPECT_EQ(page.json["page"]["limit"].asInt(), 5);

    const auto firstDay = api().get(seasonPath(season.seasonId, "/matches?matchday=1"));
    ASSERT_EQ(firstDay.json["items"].size(), 2U);
    EXPECT_EQ(firstDay.json["items"][0]["status"].asString(), "FINISHED");
    EXPECT_EQ(firstDay.json["items"][0]["homeGoals"].asInt(), 2);
    EXPECT_TRUE(firstDay.json["items"][0]["homeTeam"]["name"].isString());
}

TEST_F(ApiTest, InvalidMatchParametersAre400) {
    const auto season = playedSeason(2);
    for (const auto* query :
         {"?limit=0", "?limit=101", "?offset=-1", "?matchday=0", "?limit=abc"}) {
        SCOPED_TRACE(query);
        expectProblem(api().get(seasonPath(season.seasonId, std::string("/matches") + query)), 400);
    }
}

TEST_F(ApiTest, TopScorersAreRanked) {
    const auto season = playedSeason(2);
    const auto match = db()->execSqlSync(
                               "SELECT id FROM match WHERE season_id = $1 AND "
                               "matchday = 1",
                               season.seasonId)[0]["id"]
                           .as<std::int64_t>();
    const auto striker = data().player("Lena", "Tor");
    data().goal(match, striker, season.teamIds[0], 12);
    data().goal(match, striker, season.teamIds[0], 80);

    const auto response = api().get(seasonPath(season.seasonId, "/top-scorers?limit=5"));

    ASSERT_EQ(response.status, 200);
    ASSERT_EQ(response.json.size(), 1U);
    EXPECT_EQ(response.json[0]["rank"].asInt(), 1);
    EXPECT_EQ(response.json[0]["goals"].asInt(), 2);
    EXPECT_EQ(response.json[0]["player"]["lastName"].asString(), "Tor");
    expectProblem(api().get(seasonPath(season.seasonId, "/top-scorers?limit=51")), 400);
}

// ---------------------------------------------------------------- simulations

// Seeds must survive JSON in EVERY client. JavaScript numbers are exact only up to
// 2^53 - 1 (Number.MAX_SAFE_INTEGER): the browser showed a random seed of
// 5998818858655920000, rounded from the real one, so "same seed = same result" broke.
constexpr std::int64_t kMaxSafeSeed = 9'007'199'254'740'991;  // 2^53 - 1

TEST_F(ApiTest, RandomSeedsAreSafeForJavaScriptClients) {
    const auto season = playedSeason(4);
    for (int i = 0; i < 20; ++i) {  // random: one lucky run proves little
        const auto response = api().post(seasonPath(season.seasonId, "/simulations"),
                                         R"({"iterations": 1000})", asAdmin());
        ASSERT_EQ(response.status, 201) << response.body;
        EXPECT_LE(response.json["seed"].asInt64(), kMaxSafeSeed);
        EXPECT_GE(response.json["seed"].asInt64(), 0);
    }
}

TEST_F(ApiTest, SeedsAboveTheSafeRangeAreRefused) {
    const auto season = playedSeason(4);
    const auto largest = api().post(seasonPath(season.seasonId, "/simulations"),
                                    R"({"iterations": 1000, "seed": 9007199254740991})", asAdmin());
    ASSERT_EQ(largest.status, 201) << largest.body;
    EXPECT_EQ(largest.json["seed"].asInt64(), kMaxSafeSeed);  // returned exactly

    expectProblem(api().post(seasonPath(season.seasonId, "/simulations"),
                             R"({"iterations": 1000, "seed": 9007199254740992})", asAdmin()),
                  400);
}

TEST_F(ApiTest, SimulationReturnsConsistentProbabilities) {
    const auto season = playedSeason(4);

    const auto response = api().post(seasonPath(season.seasonId, "/simulations"),
                                     R"({"iterations": 2000})", asAdmin());

    ASSERT_EQ(response.status, 201) << response.body;
    EXPECT_EQ(response.location, seasonPath(season.seasonId, "/simulations/latest"));
    EXPECT_EQ(response.json["iterations"].asInt(), 2000);
    EXPECT_TRUE(response.json["seed"].isIntegral());  // random seed is returned

    const auto& results = response.json["results"];
    ASSERT_EQ(results.size(), 4U);
    double titleSum = 0.0;
    for (const auto& team : results) {
        titleSum += team["pTitle"].asDouble();
        double positions = 0.0;
        for (const auto& p : team["positionProbabilities"]) {
            positions += p.asDouble();
        }
        EXPECT_NEAR(positions, 1.0, 1e-9);
    }
    EXPECT_NEAR(titleSum, 1.0, 1e-9);
    // Sorted by average position
    EXPECT_LE(results[0]["averagePosition"].asDouble(), results[3]["averagePosition"].asDouble());
}

TEST_F(ApiTest, SameSeedGivesTheSameForecast) {
    const auto season = playedSeason(4);
    const std::string body = R"({"iterations": 2000, "seed": 42})";

    const auto first = api().post(seasonPath(season.seasonId, "/simulations"), body, asAdmin());
    const auto second = api().post(seasonPath(season.seasonId, "/simulations"), body, asAdmin());

    ASSERT_EQ(first.status, 201);
    ASSERT_EQ(second.status, 201);
    EXPECT_NE(first.json["id"], second.json["id"]);            // two stored runs ...
    EXPECT_EQ(first.json["results"], second.json["results"]);  // ... same numbers
}

TEST_F(ApiTest, LatestSimulationIsTheMostRecentRun) {
    const auto season = playedSeason(4);
    expectProblem(api().get(seasonPath(season.seasonId, "/simulations/latest")), 404);

    (void)api().post(seasonPath(season.seasonId, "/simulations"),
                     R"({"seed": 1, "iterations": 1000})", asAdmin());
    const auto newest = api().post(seasonPath(season.seasonId, "/simulations"),
                                   R"({"seed": 2, "iterations": 1000})", asAdmin());

    const auto latest = api().get(seasonPath(season.seasonId, "/simulations/latest"));
    ASSERT_EQ(latest.status, 200);
    EXPECT_EQ(latest.json["id"], newest.json["id"]);
    EXPECT_EQ(latest.json["seed"].asInt(), 2);
    EXPECT_EQ(latest.json["results"], newest.json["results"]);  // GET shows what POST stored
}

TEST_F(ApiTest, SimulationErrors) {
    const auto noFixtures = data().season({.teams = 4});
    const auto played = playedSeason(2);
    const auto path = seasonPath(played.seasonId, "/simulations");

    expectProblem(api().post(seasonPath(999999, "/simulations"), "{}", asAdmin()), 404);
    expectProblem(api().post(seasonPath(noFixtures.seasonId, "/simulations"), "{}", asAdmin()),
                  422);
    expectProblem(api().post(path, R"({"iterations": 5})", asAdmin()), 400);
    expectProblem(api().post(path, R"({"iterations": 2000000})", asAdmin()), 400);
    expectProblem(api().post(path, R"({"seed": -1})", asAdmin()), 400);
    expectProblem(api().post(path, R"({"seed": "abc"})", asAdmin()), 400);
    expectProblem(api().post(path, "not json", asAdmin()), 400);
    expectProblem(api().get(seasonPath(999999, "/simulations/latest")), 404);
}

}  // namespace
}  // namespace matchday::testing
