#pragma once

#include <drogon/orm/DbClient.h>
#include <drogon/utils/coroutine.h>
#include <trantor/net/EventLoop.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <vector>

#include "importer/ImportRepository.hpp"
#include "importer/Importer.hpp"
#include "importer/SourceData.hpp"

namespace matchday::service {

// Too many imports waiting or running at once. Each import is one row RUNNING in the
// database plus work queued on ONE background thread; without a limit an admin (or a
// stolen admin token) could queue imports forever.
class ImportQueueFull : public std::runtime_error {
public:
    ImportQueueFull() : std::runtime_error("too many imports are running or waiting") {}
};

// The server is shutting down and takes no new imports
class ImportsStopped : public std::runtime_error {
public:
    ImportsStopped() : std::runtime_error("the server is shutting down") {}
};

struct ImportRunDetails {
    importer::ImportRunRecord run;
    std::vector<importer::ImportIssue> issues;  // the first kMaxIssuesShown
};

// Starts imports in the background and reads their records.
//
//   start():  checks the limits, inserts the RUNNING row (fast, on the request's
//             thread), queues the slow part on the import thread, returns at once
//   worker:   Importer::complete(): network + database, BLOCKING, so never on a
//             Drogon I/O thread. One thread: imports run one after another.
class ImportService {
public:
    static constexpr long long kMaxRunning = 3;
    static constexpr int kMaxIssuesShown = 100;
    static constexpr int kRecentRuns = 20;

    ImportService(const drogon::orm::DbClientPtr& db,
                  std::shared_ptr<importer::MatchDataSource> source, trantor::EventLoop* worker);

    // The new run (status RUNNING). Throws ImportAlreadyRunning, ImportQueueFull or
    // ImportsStopped.
    [[nodiscard]] drogon::Task<importer::ImportRunRecord> start(
        importer::ImportRequest request) const;

    [[nodiscard]] drogon::Task<std::optional<ImportRunDetails>> find(std::int64_t runId) const;
    [[nodiscard]] drogon::Task<std::vector<importer::ImportRunRecord>> recent() const;

    // Shutdown: no new imports; queued ones and ones that have not started writing end
    // as FAILED "interrupted by shutdown" (see Importer::requestStop)
    void stop();

    // No import queued or running on the import thread
    [[nodiscard]] bool idle() const {
        return pending_->load() == 0;
    }

private:
    std::shared_ptr<importer::MatchDataSource> source_;
    std::shared_ptr<importer::Importer> importer_;  // shared with the queued work
    importer::ImportRepository repository_;
    trantor::EventLoop* worker_;
    // Queued + running. Shared with the queued work, which may outlive the service.
    std::shared_ptr<std::atomic<int>> pending_ = std::make_shared<std::atomic<int>>(0);
    std::atomic<bool> stopped_{false};
};

}  // namespace matchday::service
