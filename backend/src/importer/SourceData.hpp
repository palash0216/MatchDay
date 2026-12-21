#pragma once

#include <chrono>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace matchday::importer {

// What ANY source delivers, already checked and translated into our terms.
// Nothing in here is OpenLigaDB-specific: a second source would fill the same structs.
// All ids are the SOURCE's ids (as text); our database ids come in the import step.

struct ExternalTeam {
    std::string externalId;
    std::string name;
};

struct ExternalGoal {
    std::string externalId;
    std::string playerExternalId;
    std::string playerName;
    std::string playerTeamExternalId;  // the scorer's team (for an own goal: the conceding team)
    bool ownGoal = false;
    int minute = 0;  // 1-130; stoppage time stays at 45/90 (the "+n" is dropped)
};

struct ExternalMatch {
    std::string externalId;
    int matchday = 0;
    std::chrono::sys_seconds kickoff;  // UTC
    std::string homeTeamExternalId;
    std::string awayTeamExternalId;
    bool finished = false;
    std::optional<int> homeGoals;  // set exactly when finished
    std::optional<int> awayGoals;
    std::vector<ExternalGoal> goals;  // empty, or complete and adding up to the result
    // false: the source's goal list was rejected (see issues). The importer then leaves
    // stored goals alone instead of "syncing" them to an empty list.
    bool goalsComplete = true;
};

// A record we did not take, and why. Becomes a row in import_issue.
struct ImportIssue {
    std::string externalId;  // may be empty if the record had no usable id
    std::string reason;
};

struct ExternalSeason {
    std::string source;            // "openligadb"
    std::string leagueExternalId;  // "bl1"
    std::string leagueName;        // "1. Fußball-Bundesliga"
    std::string seasonExternalId;  // OpenLigaDB: "4741"
    int seasonYear = 0;            // 2024 -> season "2024/25"
    std::vector<ExternalTeam> teams;
    std::vector<ExternalMatch> matches;
    std::vector<ImportIssue> issues;
};

// The WHOLE response is unusable (not JSON, wrong shape, implausibly large, empty).
// Single bad records do not throw; they become ImportIssues.
class InvalidSourceData : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// The import logic (#77) depends only on this. Throws FetchError (network) or
// InvalidSourceData (content).
class MatchDataSource {
public:
    MatchDataSource() = default;
    MatchDataSource(const MatchDataSource&) = delete;
    MatchDataSource& operator=(const MatchDataSource&) = delete;
    MatchDataSource(MatchDataSource&&) = delete;
    MatchDataSource& operator=(MatchDataSource&&) = delete;
    virtual ~MatchDataSource() = default;

    virtual ExternalSeason fetchSeason(const std::string& leagueShortcut, int seasonYear) = 0;
};

}  // namespace matchday::importer
