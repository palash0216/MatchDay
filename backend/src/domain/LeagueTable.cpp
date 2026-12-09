#include "domain/LeagueTable.hpp"

#include <algorithm>  // std::ranges::sort, std::find_if
#include <cstddef>    // std::size_t
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>  // NEW (Stage 3)
#include <vector>

namespace matchday::domain {

namespace {  // helpers only visible inside this file

using TableIterator = std::vector<StandingRow>::iterator;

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

// CHANGED (Stage 3): rules 1-3 only. true if a is clearly better than b.
// Used for the whole table AND for the head-to-head mini table.
bool betterOnRules1To3(const StandingRow& a, const StandingRow& b) {
    if (a.points() != b.points()) {  // rule 1: more points first
        return a.points() > b.points();
    }
    if (a.goalDifference() != b.goalDifference()) {  // rule 2: better goal difference first
        return a.goalDifference() > b.goalDifference();
    }
    return a.goalsFor > b.goalsFor;  // rule 3: more goals scored first
}

// NEW (Stage 3): neither is better on rules 1-3 -> they are tied
bool tiedOnRules1To3(const StandingRow& a, const StandingRow& b) {
    return !betterOnRules1To3(a, b) && !betterOnRules1To3(b, a);
}

// Stage 2: true if a should come BEFORE b (rules 1, 2, 3, then 5)
bool comesBefore(const StandingRow& a, const StandingRow& b) {
    if (!tiedOnRules1To3(a, b)) {
        return betterOnRules1To3(a, b);
    }
    return a.teamId < b.teamId;  // rule 5: smaller team id first
}

// NEW (Stage 3): rule 4. Re-sort ONE group of tied teams [first, last)
// by a mini table built only from the matches between these teams.
void resolveTie(TableIterator first, TableIterator last, const std::vector<MatchResult>& results) {
    // 1. Which teams are in this group? Each gets an empty mini-table row.
    std::unordered_set<std::int64_t> group;
    std::unordered_map<std::int64_t, StandingRow> mini;
    for (auto it = first; it != last; ++it) {
        group.insert(it->teamId);
        mini[it->teamId].teamId = it->teamId;
    }

    // 2. Count only matches where BOTH teams are in the group (same helper as Part A!)
    for (const auto& result : results) {
        if (group.contains(result.homeTeamId) && group.contains(result.awayTeamId)) {
            addResult(mini.at(result.homeTeamId), mini.at(result.awayTeamId), result);
        }
    }

    // 3. Sort just this part of the table by the mini table, then by team id (rule 5)
    std::sort(first, last, [&mini](const StandingRow& a, const StandingRow& b) {
        return comesBefore(mini.at(a.teamId), mini.at(b.teamId));
    });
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

    // ---- Stage 2: sort by rules 1, 2, 3, 5
    std::ranges::sort(table, comesBefore);

    // ---- NEW (Stage 3): tied teams now sit next to each other. Find each group
    // of neighbours that are equal on rules 1-3 and resolve it with head-to-head.
    for (auto first = table.begin(); first != table.end();) {
        const auto last = std::find_if(first + 1, table.end(), [&first](const StandingRow& row) {
            return !tiedOnRules1To3(*first, row);
        });
        if (last - first > 1) {  // a real tie: two or more teams
            resolveTie(first, last, results);
        }
        first = last;  // continue after this group
    }

    // ---- Stage 2: positions 1, 2, 3, ...
    for (std::size_t i = 0; i < table.size(); ++i) {
        table[i].position = static_cast<int>(i + 1);
    }

    return table;
}

}  // namespace matchday::domain