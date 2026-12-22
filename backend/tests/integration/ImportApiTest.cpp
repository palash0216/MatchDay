// POST/GET /api/v1/imports against the real server. The server imports from
// TestImportSource (recorded 2024/25 data), never from the real OpenLigaDB.
#include <gtest/gtest.h>

#include <chrono>
#include <string>
#include <thread>

#include "ApiTestBase.hpp"
#include "importer/SafeHttpClient.hpp"

namespace matchday::testing {
namespace {

using namespace std::chrono_literals;

class ImportApiTest : public ApiTest {
protected:
    void SetUp() override {
        ApiTest::SetUp();
        if (!IsSkipped()) {
            source().reset();
        }
    }

    // A background import must not outlive its test: the next test empties the
    // database while it would still be writing
    void TearDown() override {
        if (!IsSkipped()) {
            source().release();
            for (int i = 0;
                 i < 500 && count("SELECT count(*) FROM import_run WHERE status = 'RUNNING'") > 0;
                 ++i) {
                std::this_thread::sleep_for(20ms);
            }
        }
        ApiTest::TearDown();
    }

    static TestImportSource& source() {
        return api().importSource();
    }

    ApiResponse startImport(const std::string& body) {
        return api().post("/api/v1/imports", body, asAdmin());
    }

    // Polls GET /api/v1/imports/{id} until the run is no longer RUNNING (max 10 s)
    Json::Value waitUntilFinished(std::int64_t runId) {
        ApiResponse response;
        for (int i = 0; i < 500; ++i) {
            response = api().get("/api/v1/imports/" + std::to_string(runId), asAdmin());
            if (response.status != 200 || response.json["status"].asString() != "RUNNING") {
                break;
            }
            std::this_thread::sleep_for(20ms);
        }
        EXPECT_EQ(response.status, 200) << response.body;
        EXPECT_NE(response.json["status"].asString(), "RUNNING") << "still running after 10 s";
        return response.json;
    }
};

TEST_F(ImportApiTest, AdminStartsAnImportAndPollsUntilItIsDone) {
    source().hold();  // so we see it while it runs
    const auto started = startImport(R"({"league": "bl1", "season": 2024})");

    ASSERT_EQ(started.status, 202) << started.body;  // accepted, not done
    const auto runId = started.json["id"].asInt64();
    EXPECT_EQ(started.location, "/api/v1/imports/" + std::to_string(runId));
    EXPECT_EQ(started.json["status"].asString(), "RUNNING");
    EXPECT_EQ(started.json["league"].asString(), "bl1");
    EXPECT_EQ(started.json["season"].asInt(), 2024);
    EXPECT_FALSE(started.json["dryRun"].asBool());
    EXPECT_TRUE(started.json["finishedAt"].isNull());
    EXPECT_EQ(started.json["startedBy"].asInt64(),
              count("SELECT id FROM app_user WHERE email = 'admin@test.example'"));

    source().release();
    const auto done = waitUntilFinished(runId);
    EXPECT_EQ(done["status"].asString(), "SUCCEEDED") << done["error"].asString();
    EXPECT_EQ(done["counts"]["created"].asInt(), 83);
    EXPECT_EQ(done["counts"]["skipped"].asInt(), 0);
    EXPECT_FALSE(done["finishedAt"].isNull());
    EXPECT_TRUE(done["error"].isNull());
    EXPECT_EQ(done["issues"].size(), 0U);

    // ... and the imported season is served by the existing endpoints
    const auto seasonId = count("SELECT id FROM season WHERE external_source = 'openligadb'");
    const auto scorers = api().get("/api/v1/seasons/" + std::to_string(seasonId) + "/top-scorers");
    ASSERT_EQ(scorers.status, 200) << scorers.body;
    EXPECT_EQ(scorers.json[0]["player"]["lastName"].asString(), "A. Kramaric");
    EXPECT_EQ(scorers.json[0]["goals"].asInt(), 3);
    const auto standings = api().get("/api/v1/seasons/" + std::to_string(seasonId) + "/standings");
    ASSERT_EQ(standings.status, 200) << standings.body;
    EXPECT_EQ(standings.json.size(), 18U);
}

TEST_F(ImportApiTest, DryRunReportsAndWritesNothing) {
    const auto started = startImport(R"({"league": "bl1", "season": 2024, "dryRun": true})");
    ASSERT_EQ(started.status, 202) << started.body;
    const auto done = waitUntilFinished(started.json["id"].asInt64());
    EXPECT_EQ(done["status"].asString(), "SUCCEEDED");
    EXPECT_TRUE(done["dryRun"].asBool());
    EXPECT_EQ(done["counts"]["created"].asInt(), 83);
    EXPECT_EQ(count("SELECT count(*) FROM match"), 0);
}

TEST_F(ImportApiTest, TheSameSeasonCannotBeImportedTwiceAtOnce) {
    source().hold();
    const auto first = startImport(R"({"league": "bl1", "season": 2024})");
    ASSERT_EQ(first.status, 202) << first.body;

    const auto second = startImport(R"({"league": "bl1", "season": 2024})");
    expectProblem(second, 409);
    EXPECT_TRUE(second.json["type"].asString().ends_with("/import-already-running")) << second.body;

    const auto otherSeason = startImport(R"({"league": "bl1", "season": 2023})");
    EXPECT_EQ(otherSeason.status, 202) << otherSeason.body;  // a different season is fine

    source().release();
    EXPECT_EQ(waitUntilFinished(first.json["id"].asInt64())["status"].asString(), "SUCCEEDED");
    EXPECT_EQ(waitUntilFinished(otherSeason.json["id"].asInt64())["status"].asString(),
              "SUCCEEDED");
    EXPECT_EQ(startImport(R"({"league": "bl1", "season": 2024})").status,
              202);  // finished: allowed again
}

TEST_F(ImportApiTest, AtMostThreeImportsRunOrWaitAtTheSameTime) {
    source().hold();
    for (const int season : {2021, 2022, 2023}) {
        ASSERT_EQ(
            startImport(R"({"league": "bl1", "season": )" + std::to_string(season) + "}").status,
            202);
    }
    const auto fourth = startImport(R"({"league": "bl1", "season": 2024})");
    expectProblem(fourth, 429);
    EXPECT_TRUE(fourth.json["type"].asString().ends_with("/import-queue-full")) << fourth.body;
    EXPECT_EQ(fourth.retryAfter, "60");
    EXPECT_EQ(count("SELECT count(*) FROM import_run"), 3);  // the fourth left no trace
}

TEST_F(ImportApiTest, AFailedImportShowsItsError) {
    source().failWith([] {
        throw importer::FetchError(importer::FetchError::Kind::HttpStatus,
                                   "HTTP 503 for /getmatchdata/bl1/2024 after 3 attempts", 3, 503);
    });
    const auto started = startImport(R"({"league": "bl1", "season": 2024})");
    ASSERT_EQ(started.status, 202) << started.body;
    const auto done = waitUntilFinished(started.json["id"].asInt64());
    EXPECT_EQ(done["status"].asString(), "FAILED");
    EXPECT_EQ(done["error"].asString(), "HTTP 503 for /getmatchdata/bl1/2024 after 3 attempts");
    EXPECT_EQ(done["counts"]["created"].asInt(), 0);
}

TEST_F(ImportApiTest, SkippedRecordsAreListedWithTheRun) {
    source().addIssue({"72299", "kickoff missing or not a UTC timestamp"});
    source().addIssue({"", "team without a valid teamId"});
    const auto started = startImport(R"({"league": "bl1", "season": 2024})");
    const auto done = waitUntilFinished(started.json["id"].asInt64());
    EXPECT_EQ(done["counts"]["skipped"].asInt(), 2);
    ASSERT_EQ(done["issues"].size(), 2U);
    EXPECT_EQ(done["issues"][0]["externalId"].asString(), "72299");
    EXPECT_EQ(done["issues"][0]["reason"].asString(), "kickoff missing or not a UTC timestamp");
    EXPECT_TRUE(done["issues"][1]["externalId"].isNull());
}

TEST_F(ImportApiTest, ListShowsTheMostRecentRunsFirst) {
    for (const int season : {2022, 2023}) {
        const auto started =
            startImport(R"({"league": "bl1", "season": )" + std::to_string(season) + "}");
        (void)waitUntilFinished(started.json["id"].asInt64());
    }
    const auto list = api().get("/api/v1/imports", asAdmin());
    ASSERT_EQ(list.status, 200) << list.body;
    ASSERT_EQ(list.json.size(), 2U);
    EXPECT_EQ(list.json[0]["season"].asInt(), 2023);
    EXPECT_EQ(list.json[1]["season"].asInt(), 2022);
    EXPECT_FALSE(list.json[0].isMember("issues"));  // details only via GET /imports/{id}
}

TEST_F(ImportApiTest, InvalidRequestsAreRejectedBeforeAnythingStarts) {
    for (const char* body : {
             "not json",
             "[]",
             R"({"season": 2024})",                                    // no league
             R"({"league": "BL1", "season": 2024})",                   // uppercase
             R"({"league": "bl1/../x", "season": 2024})",              // path tricks
             R"({"league": "https://evil.example", "season": 2024})",  // a URL is no league
             R"({"league": "bl1"})",                                   // no season
             R"({"league": "bl1", "season": "2024"})",                 // text, not a number
             R"({"league": "bl1", "season": 1900})",
             R"({"league": "bl1", "season": 2024.5})",
             R"({"league": "bl1", "season": 2024, "dryRun": "yes"})",
         }) {
        SCOPED_TRACE(body);
        expectProblem(startImport(body), 400);
    }
    EXPECT_EQ(count("SELECT count(*) FROM import_run"), 0);
}

TEST_F(ImportApiTest, UnknownOrInvalidRunIds) {
    expectProblem(api().get("/api/v1/imports/999999", asAdmin()), 404);
    expectProblem(api().get("/api/v1/imports/abc", asAdmin()), 400);
    expectProblem(api().get("/api/v1/imports/0", asAdmin()), 400);
}

}  // namespace
}  // namespace matchday::testing
