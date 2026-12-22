// GET /api/v1/seasons and /api/v1/seasons/{id} (issue #87): the frontend's entry point.
#include <gtest/gtest.h>

#include <string>

#include "ApiTestBase.hpp"
#include "TestImportSource.hpp"
#include "importer/Importer.hpp"

namespace matchday::testing {
namespace {

class SeasonListApiTest : public ApiTest {};

TEST_F(SeasonListApiTest, EmptyListWhenThereAreNoSeasons) {
    const auto response = api().get("/api/v1/seasons");
    ASSERT_EQ(response.status, 200) << response.body;
    EXPECT_TRUE(response.json.isArray());
    EXPECT_EQ(response.json.size(), 0U);
}

TEST_F(SeasonListApiTest, ShowsLeagueDatesAndProgress) {
    const auto season = data().season({.teams = 4, .relegationSpots = 1});
    const auto& t = season.teamIds;
    data().match(season.seasonId, 1, t[0], t[1], "2026-08-08T15:30:00+02:00",
                 Score{.home = 2, .away = 1});
    data().match(season.seasonId, 1, t[2], t[3], "2026-08-08T15:30:00+02:00");  // not played yet

    const auto response = api().get("/api/v1/seasons");  // public: no token
    ASSERT_EQ(response.status, 200) << response.body;
    ASSERT_EQ(response.json.size(), 1U);
    const auto& entry = response.json[0];
    EXPECT_EQ(entry["id"].asInt64(), season.seasonId);
    EXPECT_EQ(entry["name"].asString(), "2026/27");
    EXPECT_EQ(entry["league"]["id"].asInt64(), season.leagueId);
    EXPECT_FALSE(entry["league"]["name"].asString().empty());
    EXPECT_EQ(entry["status"].asString(), "PLANNED");
    EXPECT_EQ(entry["startDate"].asString(), "2026-08-01");
    EXPECT_EQ(entry["endDate"].asString(), "2027-06-30");
    EXPECT_EQ(entry["relegationSpots"].asInt(), 1);
    EXPECT_TRUE(entry["source"].isNull());  // hand-made
    EXPECT_EQ(entry["teams"].asInt(), 4);
    EXPECT_EQ(entry["matches"]["total"].asInt(), 2);
    EXPECT_EQ(entry["matches"]["finished"].asInt(), 1);
}

TEST_F(SeasonListApiTest, NewestSeasonComesFirst) {
    const auto older = data().season({.teams = 2});
    const auto newer = data().season({.teams = 2});
    db()->execSqlSync(
        "UPDATE season SET start_date = '2025-08-01', end_date = '2026-06-30' WHERE id = $1",
        older.seasonId);

    const auto response = api().get("/api/v1/seasons");
    ASSERT_EQ(response.json.size(), 2U);
    EXPECT_EQ(response.json[0]["id"].asInt64(), newer.seasonId);
    EXPECT_EQ(response.json[1]["id"].asInt64(), older.seasonId);
}

TEST_F(SeasonListApiTest, AnImportedSeasonShowsWhereItCameFrom) {
    TestImportSource source;  // the recorded 2024/25 matchday 1
    importer::ImportRequest request;
    request.leagueShortcut = "bl1";
    request.seasonYear = 2024;
    const auto report = importer::Importer(db(), source).run(request);
    ASSERT_EQ(report.status, importer::RunStatus::Succeeded) << report.error;

    const auto response = api().get("/api/v1/seasons/" + std::to_string(report.seasonId));
    ASSERT_EQ(response.status, 200) << response.body;
    EXPECT_EQ(response.json["name"].asString(), "2024/25");
    EXPECT_EQ(response.json["league"]["name"].asString(), "1. Fußball-Bundesliga");
    EXPECT_EQ(response.json["source"].asString(), "openligadb");
    EXPECT_EQ(response.json["status"].asString(), "FINISHED");
    EXPECT_EQ(response.json["startDate"].asString(), "2024-08-23");
    EXPECT_EQ(response.json["teams"].asInt(), 18);
    EXPECT_EQ(response.json["matches"]["total"].asInt(), 9);
    EXPECT_EQ(response.json["matches"]["finished"].asInt(), 9);
}

TEST_F(SeasonListApiTest, OneSeasonByIdHasTheSameShapeAsInTheList) {
    const auto season = data().season({.teams = 2});
    const auto one = api().get("/api/v1/seasons/" + std::to_string(season.seasonId));
    const auto list = api().get("/api/v1/seasons");
    ASSERT_EQ(one.status, 200) << one.body;
    EXPECT_EQ(one.json, list.json[0]);
}

TEST_F(SeasonListApiTest, UnknownOrInvalidSeasonIds) {
    expectProblem(api().get("/api/v1/seasons/999999"), 404);
    expectProblem(api().get("/api/v1/seasons/abc"), 400);
    expectProblem(api().get("/api/v1/seasons/0"), 400);
}

}  // namespace
}  // namespace matchday::testing
