// What happens to imports when the server is told to stop (SIGTERM)
#include <trantor/net/EventLoopThread.h>

#include <chrono>
#include <memory>
#include <thread>

#include "DatabaseTest.hpp"
#include "TestImportSource.hpp"
#include "service/ImportService.hpp"

namespace matchday::testing {
namespace {

using namespace std::chrono_literals;

class ImportShutdownTest : public DatabaseTest {
protected:
    void SetUp() override {
        DatabaseTest::SetUp();
        if (IsSkipped()) {
            return;
        }
        source_->reset();
        worker_.run();
        service_.emplace(db(), source_, worker_.getLoop());
    }

    void TearDown() override {
        source_->release();  // never leave the import thread waiting at the gate
        if (service_) {
            waitUntil([this] { return service_->idle(); });
        }
    }

    importer::ImportRunRecord start(int seasonYear) {
        return run(service_->start({.leagueShortcut = "bl1",
                                    .seasonYear = seasonYear,
                                    .dryRun = false,
                                    .startedByUserId = std::nullopt}));
    }

    importer::ImportRunRecord find(std::int64_t runId) {
        return run(service_->find(runId))->run;
    }

    template <typename Condition>
    static void waitUntil(Condition done) {
        for (int i = 0; i < 200 && !done(); ++i) {
            std::this_thread::sleep_for(50ms);
        }
        ASSERT_TRUE(done()) << "timed out after 10 s";
    }

    std::shared_ptr<TestImportSource> source_ = std::make_shared<TestImportSource>();
    trantor::EventLoopThread worker_{"import-shutdown-test"};
    std::optional<service::ImportService> service_;
};

// One import is fetching, one waits behind it. SIGTERM arrives: neither may write
// anything — the database must not end up with half a decision made during shutdown.
TEST_F(ImportShutdownTest, ImportsThatHaveNotStartedWritingAreInterrupted) {
    source_->hold();
    const auto fetching = start(2031);
    waitUntil([this] { return source_->fetches() == 1; });
    const auto queued = start(2032);

    service_->stop();
    EXPECT_FALSE(service_->idle()) << "the import thread still has work";
    source_->release();
    waitUntil([this] { return service_->idle(); });

    for (const auto& run : {find(fetching.id), find(queued.id)}) {
        EXPECT_EQ(run.status, "FAILED") << run.id;
        EXPECT_EQ(run.error.value_or(""), "interrupted by shutdown") << run.id;
    }
    EXPECT_EQ(source_->fetches(), 1) << "the queued import must not even fetch";
    EXPECT_EQ(count("SELECT count(*) FROM season WHERE external_id IN ('test-2031', 'test-2032')"),
              0)
        << "nothing written";
}

TEST_F(ImportShutdownTest, NoNewImportsAfterStop) {
    service_->stop();
    EXPECT_THROW((void)start(2033), service::ImportsStopped);
    EXPECT_EQ(count("SELECT count(*) FROM import_run"), 0) << "not even a run record";
}

// Without a stop, the same import goes through: the check above is about shutdown
TEST_F(ImportShutdownTest, WithoutStopTheImportFinishes) {
    const auto started = start(2034);
    waitUntil([this] { return service_->idle(); });
    EXPECT_EQ(find(started.id).status, "SUCCEEDED");
}

}  // namespace
}  // namespace matchday::testing
