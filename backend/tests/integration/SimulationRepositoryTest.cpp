// SimulationRepository against a real PostgreSQL (issue #53).
#include <gtest/gtest.h>

#include <cstdint>

#include "DatabaseTest.hpp"
#include "repository/SimulationRepository.hpp"

namespace matchday::testing {
namespace {

class SimulationRepositoryTest : public DatabaseTest {
protected:
    void SetUp() override {
        DatabaseTest::SetUp();
        if (!IsSkipped()) {
            simulations_.emplace(db());
            season_ = data().season({.teams = 2});
        }
    }
    [[nodiscard]] const repository::SimulationRepository& simulations() const {
        return *simulations_;
    }
    [[nodiscard]] const SeasonData& season() const {
        return season_;
    }

    // A small, hand-made result: team 2 is the favourite
    [[nodiscard]] repository::NewSimulationRun sampleRun(std::uint64_t seed = 42) const {
        domain::SimulationResult result{.iterations = 1000, .seed = seed, .teams = {}};
        result.teams.push_back({.teamId = season_.teamIds[1],
                                .pTitle = 0.7,
                                .pRelegation = 0.3,
                                .expectedPoints = 4.25,
                                .averagePosition = 1.3,
                                .positionProbabilities = {0.7, 0.3}});
        result.teams.push_back({.teamId = season_.teamIds[0],
                                .pTitle = 0.3,
                                .pRelegation = 0.7,
                                .expectedPoints = 1.0 / 3.0,  // not exactly representable
                                .averagePosition = 1.7,
                                .positionProbabilities = {0.3, 0.7}});
        return {.seasonId = season_.seasonId, .durationMs = 12, .result = std::move(result)};
    }

private:
    std::optional<repository::SimulationRepository> simulations_;
    SeasonData season_;
};

TEST_F(SimulationRepositoryTest, StoredRunIsReadBackUnchanged) {
    const auto runId = run(simulations().insertRun(sampleRun()));
    const auto stored = run(simulations().findRun(runId));

    ASSERT_TRUE(stored.has_value());
    EXPECT_EQ(stored->seasonId, season().seasonId);
    EXPECT_EQ(stored->iterations, 1000);
    EXPECT_EQ(stored->seed, 42);
    EXPECT_EQ(stored->durationMs, 12);
    EXPECT_FALSE(stored->createdAt.empty());
    ASSERT_EQ(stored->results.size(), 2U);

    // Sorted by average position; team names joined in
    EXPECT_EQ(stored->results[0].team.id, season().teamIds[1]);
    EXPECT_FALSE(stored->results[0].team.name.empty());
    EXPECT_DOUBLE_EQ(stored->results[0].pTitle, 0.7);
}

// DOUBLE PRECISION and the JSONB array must not lose precision
TEST_F(SimulationRepositoryTest, NumbersSurviveTheDatabaseExactly) {
    const auto runId = run(simulations().insertRun(sampleRun()));
    const auto stored = run(simulations().findRun(runId));
    ASSERT_TRUE(stored.has_value());

    const auto& weaker = stored->results[1];
    EXPECT_EQ(weaker.expectedPoints, 1.0 / 3.0);  // exact, not EXPECT_NEAR
    EXPECT_EQ(weaker.positionProbabilities, (std::vector<double>{0.3, 0.7}));
}

// Seeds use the full non-negative BIGINT range
TEST_F(SimulationRepositoryTest, LargeSeedIsStoredWithoutOverflow) {
    constexpr std::uint64_t kLargeSeed = 9'000'000'000'000'000'000ULL;  // > 2^62
    const auto runId = run(simulations().insertRun(sampleRun(kLargeSeed)));

    EXPECT_EQ(run(simulations().findRun(runId))->seed, static_cast<std::int64_t>(kLargeSeed));
}

TEST_F(SimulationRepositoryTest, LatestReturnsTheNewestRunOfThatSeason) {
    (void)run(simulations().insertRun(sampleRun(1)));
    const auto newest = run(simulations().insertRun(sampleRun(2)));

    const auto latest = run(simulations().findLatest(season().seasonId));

    ASSERT_TRUE(latest.has_value());
    EXPECT_EQ(latest->id, newest);
    EXPECT_EQ(latest->seed, 2);
}

TEST_F(SimulationRepositoryTest, LatestIsEmptyWithoutRuns) {
    EXPECT_FALSE(run(simulations().findLatest(season().seasonId)).has_value());
    EXPECT_FALSE(run(simulations().findRun(4711)).has_value());
}

// Regression (Phase 5): POST /simulations returned 500 under load because the
// run was read back before Drogon's asynchronous COMMIT had finished.
TEST_F(SimulationRepositoryTest, RunIsVisibleImmediatelyAfterInsertReturns) {
    for (int round = 0; round < 50; ++round) {
        const auto runId = run(simulations().insertRun(sampleRun()));
        ASSERT_EQ(
            count("SELECT count(*) FROM simulation_result WHERE run_id = " + std::to_string(runId)),
            2)
            << "round " << round;
    }
}

}  // namespace
}  // namespace matchday::testing
