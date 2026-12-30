#include "importer/Importer.hpp"

#include <drogon/utils/coroutine.h>
#include <trantor/utils/Logger.h>

#include <exception>
#include <utility>

namespace matchday::importer {

Importer::Importer(drogon::orm::DbClientPtr db, MatchDataSource& source, ImporterConfig config)
    : repository_(std::move(db)), source_(source), config_(std::move(config)) {}

std::int64_t Importer::begin(const ImportRequest& request) {
    const auto runId = drogon::sync_wait(
        repository_.startRun({.source = config_.source,
                              .leagueShortcut = request.leagueShortcut,
                              .seasonYear = request.seasonYear},
                             request.dryRun, request.startedByUserId, config_.staleAfter));
    if (!runId) {
        throw ImportAlreadyRunning();
    }
    return *runId;
}

ImportReport Importer::complete(std::int64_t runId, const ImportRequest& request) {
    ImportReport report;
    report.runId = runId;
    RunOutcome outcome;
    try {
        if (stopRequested_) {
            throw ImportInterrupted();  // queued, never started
        }
        auto season = source_.fetchSeason(request.leagueShortcut, request.seasonYear);
        if (stopRequested_) {
            throw ImportInterrupted();  // fetched, nothing written yet
        }
        outcome.issues = std::move(season.issues);  // what the parser skipped
        const auto applied =
            drogon::sync_wait(repository_.apply(std::move(season), request.dryRun));
        outcome.issues.insert(outcome.issues.end(), applied.issues.begin(), applied.issues.end());
        outcome.counts = applied.counts;
        outcome.status = RunStatus::Succeeded;
        report.seasonId = request.dryRun ? 0 : applied.seasonId;
    } catch (const std::exception& e) {
        // FetchError, InvalidSourceData, ImportConflict, database errors: all end here.
        // Nothing was written (one transaction), so only the run record changes.
        outcome.status = RunStatus::Failed;
        outcome.counts = {};
        outcome.error = e.what();
    }
    report.status = outcome.status;
    report.counts = outcome.counts;
    report.skipped = outcome.issues.size();
    report.issues = outcome.issues;
    report.error = outcome.error;

    try {
        drogon::sync_wait(repository_.finishRun(runId, std::move(outcome)));
    } catch (const std::exception& e) {
        // The run stays RUNNING; startRun() marks it FAILED once it is stale.
        LOG_ERROR << "import run " << runId << ": could not record the outcome: " << e.what();
    }
    LOG_INFO << "import run " << runId << " (" << request.leagueShortcut << " "
             << request.seasonYear << (request.dryRun ? ", dry run" : "") << "): "
             << (report.status == RunStatus::Succeeded ? "succeeded" : "FAILED: " + report.error)
             << ", " << report.counts.created() << " created, " << report.counts.updated()
             << " updated, " << report.counts.unchanged() << " unchanged, " << report.skipped
             << " skipped";
    return report;
}

ImportReport Importer::run(const ImportRequest& request) {
    return complete(begin(request), request);
}

}  // namespace matchday::importer
