#pragma once

#include <cstdint>
#include <vector>

namespace matchday::domain {

// The final score of one finished match.
struct MatchResult {
    std::int64_t homeTeamId = 0;
    std::int64_t awayTeamId = 0;
    int homeGoals = 0;
    int awayGoals = 0;
};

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

}  // namespace matchday::domain
