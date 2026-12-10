#include "domain/FixtureGenerator.hpp"

#include <cstddef>
#include <optional>
#include <stdexcept>
#include <unordered_set>
#include <utility>
#include <vector>

namespace matchday::domain {

std::vector<Fixture> generateDoubleRoundRobin(const std::vector<std::int64_t>& teamIds) {
    if (teamIds.size() < 2) {
        throw std::invalid_argument("A season needs at least two teams");
    }
    if (std::unordered_set<std::int64_t>(teamIds.begin(), teamIds.end()).size() != teamIds.size()) {
        throw std::invalid_argument("Duplicate team ids");
    }

    // The circle: one seat per team. Odd count -> one empty seat (the bye).
    std::vector<std::optional<std::int64_t>> circle(teamIds.begin(), teamIds.end());
    if (circle.size() % 2 == 1) {
        circle.emplace_back(std::nullopt);
    }
    const std::size_t seats = circle.size();
    const std::size_t rounds = seats - 1;

    std::vector<Fixture> firstHalf;
    for (std::size_t round = 0; round < rounds; ++round) {
        const int matchday = static_cast<int>(round + 1);
        for (std::size_t i = 0; i < seats / 2; ++i) {
            auto home = circle[i];
            auto away = circle[seats - 1 - i];
            // Fixed seat alternates home/away every round; the other pairs swap by seat
            const bool swap = (i == 0) ? (round % 2 == 1) : (i % 2 == 1);
            if (swap) {
                std::swap(home, away);
            }
            if (home && away) {  // skip the bye
                firstHalf.push_back(
                    {.matchday = matchday, .homeTeamId = *home, .awayTeamId = *away});
            }
        }
        // Rotate everyone except seat 0 one step clockwise: last seat moves to seat 1
        const auto last = circle.back();
        circle.pop_back();
        circle.insert(circle.begin() + 1, last);
    }

    std::vector<Fixture> season = firstHalf;
    for (const auto& fixture : firstHalf) {
        season.push_back({.matchday = fixture.matchday + static_cast<int>(rounds),
                          .homeTeamId = fixture.awayTeamId,
                          .awayTeamId = fixture.homeTeamId});
    }
    return season;
}

}  // namespace matchday::domain