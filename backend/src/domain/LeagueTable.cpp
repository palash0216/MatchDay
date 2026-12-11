#include "domain/LeagueTable.hpp"

#include <algorithm>
#include <cstddef>
#include <stdexcept>
#include <utility>

namespace matchday::domain {

namespace {

void addResult(StandingRow& home, StandingRow& away, int homeGoals, int awayGoals) {
    ++home.played;
    home.goalsFor += homeGoals;
    home.goalsAgainst += awayGoals;

    ++away.played;
    away.goalsFor += awayGoals;
    away.goalsAgainst += homeGoals;

    if (homeGoals > awayGoals) {
        ++home.won;
        ++away.lost;
    } else if (homeGoals < awayGoals) {
        ++away.won;
        ++home.lost;
    } else {
        ++home.drawn;
        ++away.drawn;
    }
}

// Rules 1-3 only. true if a is clearly better than b.
bool betterOnRules1To3(const StandingRow& a, const StandingRow& b) {
    if (a.points() != b.points()) {
        return a.points() > b.points();
    }
    if (a.goalDifference() != b.goalDifference()) {
        return a.goalDifference() > b.goalDifference();
    }
    return a.goalsFor > b.goalsFor;
}

bool tiedOnRules1To3(const StandingRow& a, const StandingRow& b) {
    return !betterOnRules1To3(a, b) && !betterOnRules1To3(b, a);
}

// Rules 1, 2, 3, then 5 (team id)
bool comesBefore(const StandingRow& a, const StandingRow& b) {
    if (!tiedOnRules1To3(a, b)) {
        return betterOnRules1To3(a, b);
    }
    return a.teamId < b.teamId;
}

}  // namespace

// ---------------------------------------------------------------- LeagueTableCalculator

LeagueTableCalculator::LeagueTableCalculator(std::vector<std::int64_t> teamIds)
    : teamIds_(std::move(teamIds)), rows_(teamIds_.size()), groupSlot_(teamIds_.size(), -1) {
    indexOf_.reserve(teamIds_.size());
    for (std::size_t i = 0; i < teamIds_.size(); ++i) {
        if (!indexOf_.emplace(teamIds_[i], static_cast<std::uint32_t>(i)).second) {
            throw std::invalid_argument("Duplicate team ids");
        }
    }
    table_.reserve(teamIds_.size());
    miniRows_.reserve(teamIds_.size());
}

IndexedResult LeagueTableCalculator::toIndexed(const MatchResult& result) const {
    if (result.homeTeamId == result.awayTeamId) {
        throw std::invalid_argument("A team cannot play against itself");
    }
    if (result.homeGoals < 0 || result.awayGoals < 0) {
        throw std::invalid_argument("Goals cannot be negative");
    }
    const auto home = indexOf_.find(result.homeTeamId);
    const auto away = indexOf_.find(result.awayTeamId);
    if (home == indexOf_.end() || away == indexOf_.end()) {
        throw std::invalid_argument("Result contains a team that is not in this season");
    }
    return {.home = home->second,
            .away = away->second,
            .homeGoals = result.homeGoals,
            .awayGoals = result.awayGoals};
}

const std::vector<StandingRow>& LeagueTableCalculator::compute(
    std::span<const IndexedResult> results) {
    // 1. Count (vector access by index: no hashing, no allocation)
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        rows_[i] = StandingRow{.teamId = teamIds_[i]};
    }
    for (const auto& result : results) {
        addResult(rows_[result.home], rows_[result.away], result.homeGoals, result.awayGoals);
    }

    // 2. Sort by rules 1, 2, 3, 5 (assign reuses table_'s memory)
    table_.assign(rows_.begin(), rows_.end());
    std::ranges::sort(table_, comesBefore);

    // 3. Head-to-head for each group of neighbours tied on rules 1-3
    for (std::size_t first = 0; first < table_.size();) {
        std::size_t last = first + 1;
        while (last < table_.size() && tiedOnRules1To3(table_[first], table_[last])) {
            ++last;
        }
        if (last - first > 1) {
            resolveTie(first, last, results);
        }
        first = last;
    }

    // 4. Positions
    for (std::size_t i = 0; i < table_.size(); ++i) {
        table_[i].position = static_cast<int>(i + 1);
    }
    return table_;
}

void LeagueTableCalculator::resolveTie(std::size_t first, std::size_t last,
                                       std::span<const IndexedResult> results) {
    // Mini table rows for the group; groupSlot_ maps team index -> mini row
    miniRows_.clear();
    for (std::size_t i = first; i < last; ++i) {
        const auto teamIndex = indexOf_.at(table_[i].teamId);
        groupSlot_[teamIndex] = static_cast<int>(miniRows_.size());
        miniRows_.push_back(StandingRow{.teamId = table_[i].teamId});
    }

    // Only matches where BOTH teams are in the group
    for (const auto& result : results) {
        const int home = groupSlot_[result.home];
        const int away = groupSlot_[result.away];
        if (home >= 0 && away >= 0) {
            addResult(miniRows_[static_cast<std::size_t>(home)],
                      miniRows_[static_cast<std::size_t>(away)], result.homeGoals,
                      result.awayGoals);
        }
    }

    // Sort just this range by the mini table, then team id
    const auto miniOf = [this](const StandingRow& row) -> const StandingRow& {
        return miniRows_[static_cast<std::size_t>(groupSlot_[indexOf_.at(row.teamId)])];
    };
    const auto begin = table_.begin() + static_cast<std::ptrdiff_t>(first);
    const auto end = table_.begin() + static_cast<std::ptrdiff_t>(last);
    std::sort(begin, end, [&miniOf](const StandingRow& a, const StandingRow& b) {
        return comesBefore(miniOf(a), miniOf(b));
    });

    // Reset the slots for the next group
    for (auto it = begin; it != end; ++it) {
        groupSlot_[indexOf_.at(it->teamId)] = -1;
    }
}

// ---------------------------------------------------------------- computeStandings

std::vector<StandingRow> computeStandings(const std::vector<std::int64_t>& teamIds,
                                          const std::vector<MatchResult>& results) {
    LeagueTableCalculator calculator(teamIds);
    std::vector<IndexedResult> indexed;
    indexed.reserve(results.size());
    for (const auto& result : results) {
        indexed.push_back(calculator.toIndexed(result));
    }
    return calculator.compute(indexed);
}

}  // namespace matchday::domain
