#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "OpenLigaDbTestData.hpp"
#include "importer/OpenLigaDbSource.hpp"

namespace matchday::importer {
namespace {

// Stands in for SafeHttpClient: no network, answers with the recorded files and
// remembers which paths were requested
class FakeFetcher final : public JsonFetcher {
public:
    std::vector<std::string> paths;
    bool failNetwork = false;

    FetchResponse getJson(const std::string& path) override {
        paths.push_back(path);
        if (failNetwork) {
            throw FetchError(FetchError::Kind::Timeout, "timeout for " + path + " after 3 attempts",
                             3);
        }
        if (path.starts_with("/getavailableteams/")) {
            return {.body = testdata::teamsJson(), .attempts = 1};
        }
        return {.body = testdata::matchesJson(), .attempts = 1};
    }
};

TEST(OpenLigaDbSource, FetchesTeamsAndMatchesThenParses) {
    FakeFetcher fetcher;
    OpenLigaDbSource source(fetcher);
    const auto season = source.fetchSeason("bl1", 2024);
    EXPECT_EQ(fetcher.paths,
              (std::vector<std::string>{"/getavailableteams/bl1/2024", "/getmatchdata/bl1/2024"}));
    EXPECT_EQ(season.teams.size(), 18U);
    EXPECT_EQ(season.matches.size(), 9U);
}

TEST(OpenLigaDbSource, RejectsBadParametersBeforeAnyRequest) {
    FakeFetcher fetcher;
    OpenLigaDbSource source(fetcher);
    EXPECT_THROW((void)source.fetchSeason("../admin", 2024), InvalidSourceData);
    EXPECT_THROW((void)source.fetchSeason("bl1?x=1", 2024), InvalidSourceData);
    EXPECT_THROW((void)source.fetchSeason("bl1", 3000), InvalidSourceData);
    EXPECT_TRUE(fetcher.paths.empty());
}

TEST(OpenLigaDbSource, NetworkErrorsPassThrough) {
    FakeFetcher fetcher;
    fetcher.failNetwork = true;
    OpenLigaDbSource source(fetcher);
    EXPECT_THROW((void)source.fetchSeason("bl1", 2024), FetchError);
}

}  // namespace
}  // namespace matchday::importer
