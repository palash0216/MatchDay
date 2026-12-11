#include "domain/Random.hpp"

#include <cmath>
#include <cstddef>
#include <stdexcept>

namespace matchday::domain {

Random::Random(std::uint64_t seed) : engine_(seed) {}

double Random::uniform() {
    // Keep the top 53 bits of the 64-bit output and scale them to [0, 1):
    // 2^-53 = 1.0 / 9007199254740992
    constexpr double kTwoToMinus53 = 1.0 / 9007199254740992.0;
    return static_cast<double>(engine_() >> 11U) * kTwoToMinus53;
}

int Random::poisson(double lambda) {
    if (lambda < 0.0) {
        throw std::invalid_argument("lambda must not be negative");
    }
    // Inverse transform sampling: draw u in [0, 1), then walk up the cumulative
    // distribution P(0), P(0)+P(1), ... until it passes u. Fast for football-sized
    // lambdas (a handful of steps on average).
    const double u = uniform();
    double probability = std::exp(-lambda);  // P(0)
    double cumulative = probability;
    int k = 0;
    constexpr int kSafetyLimit = 1000;  // guards against rounding leaving cumulative < u
    while (u >= cumulative && k < kSafetyLimit) {
        ++k;
        probability *= lambda / k;  // P(k) = P(k-1) * lambda / k
        cumulative += probability;
    }
    return k;
}

PoissonSampler::PoissonSampler(double lambda) {
    if (lambda < 0.0) {
        throw std::invalid_argument("lambda must not be negative");
    }
    // Same arithmetic, in the same order, as Random::poisson -> identical results
    double probability = std::exp(-lambda);
    double cumulative = probability;
    cumulative_.push_back(cumulative);
    constexpr int kSafetyLimit = 1000;
    for (int k = 1; k <= kSafetyLimit && cumulative < 1.0; ++k) {
        probability *= lambda / k;
        const double next = cumulative + probability;
        if (next == cumulative) {  // no longer changes in double precision
            break;
        }
        cumulative = next;
        cumulative_.push_back(cumulative);
    }
}

int PoissonSampler::sample(Random& random) const {
    const double u = random.uniform();
    std::size_t k = 0;
    while (k < cumulative_.size() && u >= cumulative_[k]) {
        ++k;
    }
    return static_cast<int>(k);
}

std::uint64_t deriveSeed(std::uint64_t baseSeed, std::uint64_t stream) {
    // SplitMix64 (Steele, Lea, Flood 2014): add a large odd constant, then mix the bits
    std::uint64_t z = baseSeed + (stream + 1) * 0x9E3779B97F4A7C15ULL;
    z = (z ^ (z >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27U)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31U);
}

}  // namespace matchday::domain
