#pragma once

#include <cstdint>
#include <span>
#include <unordered_map>
#include <vector>

#include "domain/MatchResult.hpp"

namespace matchday::domain {

// One line of the league table.
struct StandingRow {
    int position = 0;  // 1 = top of the table
    std::int64_t teamId = 0;
    int played = 0;
    int won = 0;
    int drawn = 0;
    int lost = 0;
    int goalsFor = 0;
    int goalsAgainst = 0;

    [[nodiscard]] int goalDifference() const {
        return goalsFor - goalsAgainst;
    }
    [[nodiscard]] int points() const {
        return 3 * won + drawn;
    }
};

// Computes the league table.
//
// `teamIds`: every team of the season (teams without matches appear with zeros).
// `results`: all finished matches.
//
// Ranking rules, applied in this order:
//   1. points                      (win = 3, draw = 1, loss = 0)
//   2. goal difference
//   3. goals scored
//   4. head-to-head: a "mini table" built ONLY from the matches between the
//      teams that are still tied, compared by points, goal difference, goals scored
//   5. team id ascending           (so the result is always deterministic)
//
// Throws std::invalid_argument if a result contains a team that is not in `teamIds`,
// a team playing itself, or negative goals.
[[nodiscard]] std::vector<StandingRow> computeStandings(const std::vector<std::int64_t>& teamIds,
                                                        const std::vector<MatchResult>& results);

// A result where teams are positions 0..n-1 in the calculator's team list instead of ids.
// Built once (validated), then used many times without any hash lookups.
struct IndexedResult {
    std::uint32_t home = 0;
    std::uint32_t away = 0;
    int homeGoals = 0;
    int awayGoals = 0;
};

// The same ranking rules as computeStandings, for computing MANY tables over the same
// teams (the season simulator): team lookups happen once, and all buffers are reused,
// so compute() does no memory allocation after the first call.
// Not thread-safe: use one calculator per thread.
class LeagueTableCalculator {
public:
    // Throws std::invalid_argument for duplicate team ids.
    explicit LeagueTableCalculator(std::vector<std::int64_t> teamIds);

    // Validates and converts. Throws std::invalid_argument like computeStandings.
    [[nodiscard]] IndexedResult toIndexed(const MatchResult& result) const;

    // The table for these results. The reference stays valid until the next compute().
    const std::vector<StandingRow>& compute(std::span<const IndexedResult> results);

    [[nodiscard]] std::size_t teamCount() const {
        return teamIds_.size();
    }

    // Position of a team in the constructor's list. Throws std::out_of_range if unknown.
    [[nodiscard]] std::uint32_t indexOf(std::int64_t teamId) const {
        return indexOf_.at(teamId);
    }

private:
    void resolveTie(std::size_t first, std::size_t last, std::span<const IndexedResult> results);

    std::vector<std::int64_t> teamIds_;
    std::unordered_map<std::int64_t, std::uint32_t> indexOf_;
    std::vector<StandingRow> rows_;      // indexed by team index
    std::vector<StandingRow> table_;     // sorted result
    std::vector<int> groupSlot_;         // team index -> slot in the current tie group, or -1
    std::vector<StandingRow> miniRows_;  // head-to-head mini table of the current group
};

}  // namespace matchday::domain
