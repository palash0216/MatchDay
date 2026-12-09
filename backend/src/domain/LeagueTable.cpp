#include "domain/LeagueTable.hpp"

#include <algorithm>  // NEW: std::ranges::sort
#include <cstddef>    // NEW: std::size_t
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

// NEW (Stage 2): true if a should come BEFORE b in the table (rules 1, 2, 3, 5)
bool comesBefore(const StandingRow& a, const StandingRow& b) {
    if (a.points() != b.points()) {  // rule 1: more points first
        return a.points() > b.points();
    }
    if (a.goalDifference() != b.goalDifference()) {  // rule 2: better goal difference first
        return a.goalDifference() > b.goalDifference();
    }
    if (a.goalsFor != b.goalsFor) {  // rule 3: more goals scored first
        return a.goalsFor > b.goalsFor;
    }
    return a.teamId < b.teamId;  // rule 5: smaller team id first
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

    // ---- NEW (Stage 2): sort by rules 1, 2, 3, 5
    std::ranges::sort(table, comesBefore);

    // ---- Stage 3 (later): resolve groups of tied teams with head-to-head

    // ---- NEW (Stage 2): positions 1, 2, 3, ...
    for (std::size_t i = 0; i < table.size(); ++i) {
        table[i].position = static_cast<int>(i + 1);
    }

    return table;
}

}  // namespace matchday::domain