#pragma once

#include <cstdint>

namespace matchday::domain {

// The final score of one finished match.
// Shared by the league table, Elo ratings and (later) the season simulator.
struct MatchResult {
    std::int64_t homeTeamId = 0;
    std::int64_t awayTeamId = 0;
    int homeGoals = 0;
    int awayGoals = 0;
};

}  // namespace matchday::domain
