#pragma once

#include <drogon/orm/DbClient.h>
#include <drogon/utils/coroutine.h>

#include <chrono>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "importer/SourceData.hpp"

namespace matchday::importer {

// What happened to the records of one kind
struct EntityCounts {
    int created = 0;
    int updated = 0;
    int unchanged = 0;
};

struct ImportCounts {
    EntityCounts league;
    EntityCounts season;
    EntityCounts teams;
    EntityCounts players;
    EntityCounts matches;
    EntityCounts goals;
    int goalsRemoved = 0;  // goals the source no longer lists (e.g. disallowed by VAR)

    [[nodiscard]] int created() const;
    [[nodiscard]] int updated() const;  // includes goalsRemoved
    [[nodiscard]] int unchanged() const;
};

struct ApplyResult {
    std::int64_t seasonId = 0;
    ImportCounts counts;
    std::vector<ImportIssue> issues;  // found while writing (e.g. name clash with hand-made data)
};

enum class RunStatus : std::uint8_t { Succeeded, Failed };

struct RunOutcome {
    RunStatus status = RunStatus::Failed;
    ImportCounts counts;
    std::vector<ImportIssue> issues;
    std::string error;  // empty when succeeded
};

struct RunKey {
    std::string source;  // "openligadb"
    std::string leagueShortcut;
    int seasonYear = 0;
};

// The data cannot be written without breaking a rule we do not want to break silently,
// e.g. a hand-made league already has this name. The whole import fails.
class ImportConflict : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// One row of import_run, as the API and the CLI show it
struct ImportRunRecord {
    std::int64_t id = 0;
    std::string source;
    std::string leagueShortcut;
    int seasonYear = 0;
    bool dryRun = false;
    std::string status;  // RUNNING, SUCCEEDED, FAILED
    std::optional<std::int64_t> startedByUserId;
    std::string startedAt;                  // ISO 8601, UTC
    std::optional<std::string> finishedAt;  // empty while RUNNING
    int created = 0;
    int updated = 0;
    int unchanged = 0;
    int skipped = 0;
    std::optional<std::string> error;
};

// All SQL of the import. Every change of imported data happens in ONE transaction.
class ImportRepository {
public:
    static constexpr std::size_t kMaxStoredIssues = 1'000;

    explicit ImportRepository(drogon::orm::DbClientPtr db);

    // Inserts a RUNNING import_run. std::nullopt: one is already running for this key.
    // A RUNNING row older than `staleAfter` is first marked FAILED ("interrupted"):
    // the server that ran it died, and it must not block imports forever.
    [[nodiscard]] drogon::Task<std::optional<std::int64_t>> startRun(
        RunKey key, bool dryRun, std::optional<std::int64_t> startedByUserId,
        std::chrono::minutes staleAfter) const;

    // Upserts league, season, teams, players, matches and goals by external id, in ONE
    // transaction. Dry run: everything is executed and counted, then rolled back.
    [[nodiscard]] drogon::Task<ApplyResult> apply(ExternalSeason season, bool dryRun) const;

    // RUNNING -> SUCCEEDED/FAILED with counts, error and issues (capped).
    [[nodiscard]] drogon::Task<void> finishRun(std::int64_t runId, RunOutcome outcome) const;

    // --- Reading the bookkeeping (API, CLI) ---
    [[nodiscard]] drogon::Task<std::optional<ImportRunRecord>> findRun(std::int64_t runId) const;
    [[nodiscard]] drogon::Task<std::vector<ImportRunRecord>> recentRuns(int limit) const;
    [[nodiscard]] drogon::Task<std::vector<ImportIssue>> issuesOf(std::int64_t runId,
                                                                  int limit) const;
    // RUNNING and not stale, over all leagues and seasons
    [[nodiscard]] drogon::Task<long long> runningCount(std::chrono::minutes staleAfter) const;

private:
    drogon::orm::DbClientPtr db_;
};

}  // namespace matchday::importer
