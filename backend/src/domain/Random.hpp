#pragma once

#include <cstdint>
#include <random>
#include <vector>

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

// Fast Poisson sampling when the same lambda is used millions of times (the simulator):
// the cumulative probabilities are computed ONCE, so each sample is just one uniform()
// and a short scan, with no exp() call. Gives exactly the same numbers as
// Random::poisson(lambda) for the same random stream.
class PoissonSampler {
public:
    explicit PoissonSampler(double lambda);

    [[nodiscard]] int sample(Random& random) const;

private:
    std::vector<double> cumulative_;  // P(X <= 0), P(X <= 1), ...
};

// Turns (base seed, stream number) into a well-mixed, independent-looking seed,
// e.g. one stream per thread: deriveSeed(42, 0), deriveSeed(42, 1), ...
// (SplitMix64: neighbouring inputs give completely different outputs.)
[[nodiscard]] std::uint64_t deriveSeed(std::uint64_t baseSeed, std::uint64_t stream);

}  // namespace matchday::domain
