#include "service/ImportService.hpp"

#include <stdexcept>
#include <utility>

namespace matchday::service {

ImportService::ImportService(const drogon::orm::DbClientPtr& db,
                             std::shared_ptr<importer::MatchDataSource> source,
                             trantor::EventLoop* worker)
    : source_(std::move(source)),
      importer_(std::make_shared<importer::Importer>(db, *source_)),
      repository_(db),
      worker_(worker) {}

drogon::Task<importer::ImportRunRecord> ImportService::start(
    importer::ImportRequest request) const {
    if (stopped_) {
        throw ImportsStopped();
    }
    const auto& config = importer_->config();
    // A soft limit: two requests at the same moment may both pass (then 4 instead of 3).
    // Good enough for a guard against piling up; the hard rule (one per league and
    // season) is enforced by the database.
    if (co_await repository_.runningCount(config.staleAfter) >= kMaxRunning) {
        throw ImportQueueFull();
    }
    const auto runId =
        co_await repository_.startRun({.source = config.source,
                                       .leagueShortcut = request.leagueShortcut,
                                       .seasonYear = request.seasonYear},
                                      request.dryRun, request.startedByUserId, config.staleAfter);
    if (!runId) {
        throw importer::ImportAlreadyRunning();
    }
    // The lambda keeps importer and source alive even if the service went away
    ++*pending_;
    worker_->queueInLoop(
        [importer = importer_, source = source_, pending = pending_, id = *runId, request] {
            (void)importer->complete(id, request);  // never throws; outcome is in import_run
            --*pending;
        });
    // Usually still RUNNING; a very fast import may already be finished here
    auto run = co_await repository_.findRun(*runId);
    if (!run) {
        throw std::logic_error("import run disappeared right after it was created");
    }
    co_return std::move(*run);
}

void ImportService::stop() {
    stopped_.store(true);
    importer_->requestStop();
}

drogon::Task<std::optional<ImportRunDetails>> ImportService::find(std::int64_t runId) const {
    auto run = co_await repository_.findRun(runId);
    if (!run) {
        co_return std::nullopt;
    }
    auto issues = co_await repository_.issuesOf(runId, kMaxIssuesShown);
    co_return ImportRunDetails{.run = std::move(*run), .issues = std::move(issues)};
}

drogon::Task<std::vector<importer::ImportRunRecord>> ImportService::recent() const {
    co_return co_await repository_.recentRuns(kRecentRuns);
}

}  // namespace matchday::service
