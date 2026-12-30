#pragma once

#include <drogon/orm/DbClient.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "importer/ImportRepository.hpp"
#include "importer/SourceData.hpp"

namespace matchday::importer {

struct ImportRequest {
    std::string leagueShortcut;  // "bl1"
    int seasonYear = 0;          // 2024
    bool dryRun = false;
    std::optional<std::int64_t> startedByUserId;  // empty: started from the command line
};

struct ImportReport {
    std::int64_t runId = 0;
    RunStatus status = RunStatus::Failed;
    std::int64_t seasonId = 0;  // 0 if failed or dry run of a new season
    ImportCounts counts;
    std::size_t skipped = 0;
    std::vector<ImportIssue> issues;  // all of them (the database keeps at most 1000)
    std::string error;
};

class ImportAlreadyRunning : public std::runtime_error {
public:
    ImportAlreadyRunning()
        : std::runtime_error("an import for this league and season is already running") {}
};

// The server is shutting down; the import had not started writing yet
class ImportInterrupted : public std::runtime_error {
public:
    ImportInterrupted() : std::runtime_error("interrupted by shutdown") {}
};

struct ImporterConfig {
    std::string source = "openligadb";
    std::chrono::minutes staleAfter{30};  // RUNNING longer than this = its server died
};

// Runs an import from start to end:
//   1. begin():    import_run row (RUNNING), refused if one is running for the same key
//   2. complete(): fetch from the source (OUTSIDE any transaction: never hold database
//                  locks while waiting for the network), write everything in ONE
//                  transaction, record the outcome
//
// BLOCKING (waits for network and database). Call it from a worker thread, never from a
// Drogon event loop thread.
class Importer {
public:
    Importer(drogon::orm::DbClientPtr db, MatchDataSource& source, ImporterConfig config = {});

    // The run id. Throws ImportAlreadyRunning.
    std::int64_t begin(const ImportRequest& request);

    // Never throws: whatever goes wrong ends up as FAILED with an error in import_run
    // (unless even that cannot be written, e.g. the database is gone; then it logs).
    ImportReport complete(std::int64_t runId, const ImportRequest& request);

    // begin() + complete()
    ImportReport run(const ImportRequest& request);

    // Shutdown: from now on complete() ends as FAILED "interrupted by shutdown" — before
    // fetching, and after fetching but before writing. Once the write transaction has
    // begun it is finished (seconds); stopping there would only waste the work.
    // Safe to call from any thread.
    void requestStop() {
        stopRequested_.store(true);
    }

    [[nodiscard]] const ImporterConfig& config() const {
        return config_;
    }

private:
    ImportRepository repository_;
    MatchDataSource&
        source_;  // NOLINT(cppcoreguidelines-avoid-const-or-ref-data-members): outlives us
    ImporterConfig config_;
    std::atomic<bool> stopRequested_{false};
};

}  // namespace matchday::importer
