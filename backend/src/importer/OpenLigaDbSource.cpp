#include "importer/OpenLigaDbSource.hpp"

#include <utility>

#include "importer/OpenLigaDbParser.hpp"

namespace matchday::importer {

ExternalSeason OpenLigaDbSource::fetchSeason(const std::string& leagueShortcut, int seasonYear) {
    // Checked BEFORE they become part of a URL (the client's path check is the second line)
    if (!OpenLigaDbParser::isValidLeagueShortcut(leagueShortcut)) {
        throw InvalidSourceData("invalid league shortcut");
    }
    if (!OpenLigaDbParser::isValidSeasonYear(seasonYear)) {
        throw InvalidSourceData("invalid season year");
    }
    const auto suffix = "/" + leagueShortcut + "/" + std::to_string(seasonYear);
    const auto teams = fetcher_.getJson("/getavailableteams" + suffix);
    const auto matches = fetcher_.getJson("/getmatchdata" + suffix);
    return OpenLigaDbParser::parse({.teamsJson = teams.body, .matchesJson = matches.body},
                                   leagueShortcut, seasonYear);
}

namespace {

// Owns the HTTP client the adapter talks through (member order: client first)
class OwningOpenLigaDbSource final : public MatchDataSource {
public:
    explicit OwningOpenLigaDbSource(HttpClientConfig config) : client_(std::move(config)) {}

    ExternalSeason fetchSeason(const std::string& leagueShortcut, int seasonYear) override {
        return source_.fetchSeason(leagueShortcut, seasonYear);
    }

private:
    SafeHttpClient client_;
    OpenLigaDbSource source_{client_};
};

}  // namespace

std::shared_ptr<MatchDataSource> makeOpenLigaDbSource(HttpClientConfig config) {
    return std::make_shared<OwningOpenLigaDbSource>(std::move(config));
}

}  // namespace matchday::importer
