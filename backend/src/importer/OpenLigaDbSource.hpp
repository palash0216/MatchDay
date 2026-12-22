#pragma once

#include <memory>
#include <string>

#include "importer/SafeHttpClient.hpp"
#include "importer/SourceData.hpp"

namespace matchday::importer {

// The OpenLigaDB ADAPTER: two GET requests, then OpenLigaDbParser.
//   GET /getavailableteams/{league}/{season}
//   GET /getmatchdata/{league}/{season}
class OpenLigaDbSource final : public MatchDataSource {
public:
    explicit OpenLigaDbSource(JsonFetcher& fetcher) : fetcher_(fetcher) {}

    ExternalSeason fetchSeason(const std::string& leagueShortcut, int seasonYear) override;

private:
    JsonFetcher& fetcher_;  // NOLINT(cppcoreguidelines-avoid-const-or-ref-data-members):
                            // non-owning, outlives us
};

// The production source: SafeHttpClient (fixed OpenLigaDB URL) + OpenLigaDbSource,
// owned together
std::shared_ptr<MatchDataSource> makeOpenLigaDbSource(HttpClientConfig config = {});

}  // namespace matchday::importer
