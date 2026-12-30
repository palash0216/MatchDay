#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <string>

#include "OpenLigaDbTestData.hpp"
#include "importer/OpenLigaDbParser.hpp"
#include "importer/SourceData.hpp"

namespace matchday::testing {

// What the TEST SERVER imports from instead of OpenLigaDB: the recorded 2024/25 data.
// Tests can change it, make it fail, or hold it at a gate to see what happens WHILE an
// import runs. It is called on the server's import thread, so everything is locked.
class TestImportSource final : public importer::MatchDataSource {
public:
    importer::ExternalSeason fetchSeason(const std::string& leagueShortcut,
                                         int seasonYear) override {
        ++fetches_;  // before the gate: "an import is fetching right now"
        std::unique_lock lock(mutex_);
        // Never wait forever: a forgotten release() must not hang the whole test run
        (void)gateOpened_.wait_for(lock, std::chrono::seconds(10), [this] { return !held_; });
        if (failure_) {
            failure_();
        }
        auto season = data_;
        season.leagueExternalId = leagueShortcut;
        season.seasonYear = seasonYear;
        if (seasonYear != 2024) {  // another season: other ids, so it is a separate season
            season.seasonExternalId = "test-" + std::to_string(seasonYear);
            for (auto& match : season.matches) {
                match.externalId = std::to_string(seasonYear) + match.externalId;
                match.kickoff += std::chrono::years{seasonYear - 2024};
                for (auto& goal : match.goals) {
                    goal.externalId = std::to_string(seasonYear) + goal.externalId;
                }
            }
        }
        return season;
    }

    void reset() {
        const std::scoped_lock lock(mutex_);
        data_ = recorded();
        failure_ = nullptr;
        held_ = false;
        fetches_ = 0;
        gateOpened_.notify_all();
    }

    // How often fetchSeason() was called since reset()
    [[nodiscard]] int fetches() const {
        return fetches_.load();
    }

    void hold() {
        const std::scoped_lock lock(mutex_);
        held_ = true;
    }

    void release() {
        const std::scoped_lock lock(mutex_);
        held_ = false;
        gateOpened_.notify_all();
    }

    void failWith(std::function<void()> failure) {
        const std::scoped_lock lock(mutex_);
        failure_ = std::move(failure);
    }

    void addIssue(importer::ImportIssue issue) {
        const std::scoped_lock lock(mutex_);
        data_.issues.push_back(std::move(issue));
    }

private:
    std::atomic<int> fetches_{0};

    static importer::ExternalSeason recorded() {
        const auto teams = importer::testdata::teamsJson();
        const auto matches = importer::testdata::matchesJson();
        return importer::OpenLigaDbParser::parse({.teamsJson = teams, .matchesJson = matches},
                                                 "bl1", 2024);
    }

    std::mutex mutex_;
    std::condition_variable gateOpened_;
    importer::ExternalSeason data_ = recorded();
    std::function<void()> failure_;
    bool held_ = false;
};

}  // namespace matchday::testing
