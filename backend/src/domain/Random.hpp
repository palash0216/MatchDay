#pragma once

#include <cstdint>
#include <random>

namespace matchday::domain {

// Seeded random numbers for the simulator.
//
// Same seed -> exactly the same sequence, on every machine and compiler:
// - std::mt19937_64 (the engine) is fully specified by the C++ standard.
// - The standard *distributions* (uniform_real_distribution, poisson_distribution, ...)
//   are NOT: libstdc++, libc++ and MSVC may return different values for the same seed.
//   So uniform() and poisson() are implemented here, on top of the raw engine output.
class Random {
public:
    explicit Random(std::uint64_t seed);

    // A number in [0, 1), with 53 random bits (the full precision of a double)
    [[nodiscard]] double uniform();

    // A Poisson-distributed count with mean lambda (lambda >= 0), e.g. goals in a match
    [[nodiscard]] int poisson(double lambda);

private:
    std::mt19937_64 engine_;
};

// Turns (base seed, stream number) into a well-mixed, independent-looking seed,
// e.g. one stream per thread: deriveSeed(42, 0), deriveSeed(42, 1), ...
// (SplitMix64: neighbouring inputs give completely different outputs.)
[[nodiscard]] std::uint64_t deriveSeed(std::uint64_t baseSeed, std::uint64_t stream);

}  // namespace matchday::domain
