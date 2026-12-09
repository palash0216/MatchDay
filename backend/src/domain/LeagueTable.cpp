#include "domain/LeagueTable.hpp"

#include <stdexcept>
#include <unordered_map>
#include <vector>

namespace matchday::domain {

namespace {  // helpers only visible inside this file

// Part A: apply ONE result to the two teams' rows
void addResult(StandingRow& home, StandingRow& away, const MatchResult& result) {
    ++home.played;
    home.goalsFor += result.homeGoals;
    home.goalsAgainst += result.awayGoals;

    ++away.played;
    away.goalsFor += result.awayGoals;
    away.goalsAgainst += result.homeGoals;

    if (result.homeGoals > result.awayGoals) {
        ++home.won;
        ++away.lost;
    } else if (result.homeGoals < result.awayGoals) {
        ++away.won;
        ++home.lost;
    } else {
        ++home.drawn;
        ++away.drawn;
    }
}

}  // namespace

std::vector<StandingRow> computeStandings(const std::vector<std::int64_t>& teamIds,
                                          const std::vector<MatchResult>& results) {
    // ---- Part B, step 1: one empty row ("notebook page") per team
    std::unordered_map<std::int64_t, StandingRow> rows;
    for (const auto teamId : teamIds) {
        rows[teamId].teamId = teamId;
    }

    // ---- Part B, step 2: validate each result, then count it
    for (const auto& result : results) {
        if (result.homeTeamId == result.awayTeamId) {
            throw std::invalid_argument("A team cannot play against itself");
        }
        if (result.homeGoals < 0 || result.awayGoals < 0) {
            throw std::invalid_argument("Goals cannot be negative");
        }
        if (!rows.contains(result.homeTeamId) || !rows.contains(result.awayTeamId)) {
            throw std::invalid_argument("Result contains a team that is not in this season");
        }

        addResult(rows.at(result.homeTeamId), rows.at(result.awayTeamId), result);
    }

    // ---- Part C: copy the rows from the map into the vector we return
    std::vector<StandingRow> table;
    table.reserve(rows.size());
    for (const auto& [teamId, row] : rows) {
        table.push_back(row);
    }

    // ---- Stage 2 (next): sort the table (rules 1-3, then team id) and set positions
    // ---- Stage 3 (later): resolve groups of tied teams with head-to-head

    return table;
}

}  // namespace matchday::domain