#pragma once

#include <cstdint>
#include <vector>

namespace matchday::domain {

// One scheduled match of the season.
struct Fixture {
    int matchday = 0;  // 1, 2, 3, ...
    std::int64_t homeTeamId = 0;
    std::int64_t awayTeamId = 0;
};

// Generates a double round-robin season: every team plays every other team
// twice, once at home and once away.
//
// - First half: matchdays 1 .. R, where R = n - 1 for an even number of teams n,
//   and R = n for an odd n (a "bye" is added so the circle method works;
//   each matchday one team doesn't play).
// - Second half: matchdays R + 1 .. 2R repeat the first half in the same order
//   with home and away swapped (matchday R + k mirrors matchday k).
// - No team plays twice on the same matchday.
// - In each half, every team's home and away games differ by at most 1
//   (for an even number of teams).
//
// Throws std::invalid_argument for fewer than 2 teams or duplicate team ids.
[[nodiscard]] std::vector<Fixture> generateDoubleRoundRobin(
    const std::vector<std::int64_t>& teamIds);

}  // namespace matchday::domain
