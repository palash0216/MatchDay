#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <random>
#include <stdexcept>
#include <vector>

#include "domain/Random.hpp"

using matchday::domain::deriveSeed;
using matchday::domain::Random;

// ---------------------------------------------------------------- reproducibility

TEST(Random, TheEngineIsStandardisedEverywhere) {
    // The C++ standard fixes this exact value (10000th output for the default seed 5489).
    // Any conforming compiler on any platform must produce it.
    std::mt19937_64 engine;
    engine.discard(9999);
    EXPECT_EQ(engine(), 9981545732273789042ULL);
}

TEST(Random, SameSeedGivesTheSameSequence) {
    Random a(42);
    Random b(42);
    for (int i = 0; i < 1000; ++i) {
        ASSERT_EQ(a.uniform(), b.uniform()) << "differs at draw " << i;
        ASSERT_EQ(a.poisson(1.5), b.poisson(1.5)) << "differs at draw " << i;
    }
}

TEST(Random, DifferentSeedsGiveDifferentSequences) {
    Random a(1);
    Random b(2);
    int equal = 0;
    for (int i = 0; i < 100; ++i) {
        if (a.uniform() == b.uniform()) {
            ++equal;
        }
    }
    EXPECT_EQ(equal, 0);
}

// ---------------------------------------------------------------- uniform

TEST(Random, UniformStaysInZeroToOne) {
    Random random(7);
    for (int i = 0; i < 100'000; ++i) {
        const double u = random.uniform();
        ASSERT_GE(u, 0.0);
        ASSERT_LT(u, 1.0);
    }
}

TEST(Random, UniformHasMeanOneHalf) {
    Random random(7);
    double sum = 0.0;
    constexpr int kDraws = 200'000;
    for (int i = 0; i < kDraws; ++i) {
        sum += random.uniform();
    }
    EXPECT_NEAR(sum / kDraws, 0.5, 0.005);
}

// ---------------------------------------------------------------- poisson
// Statistical tests with a FIXED seed are deterministic: they give the same
// numbers on every run, so they can never be "flaky".

TEST(Random, PoissonSampleMeanAndVarianceAreLambda) {
    Random random(2026);
    constexpr double kLambda = 1.6;
    constexpr int kDraws = 200'000;

    double sum = 0.0;
    double sumOfSquares = 0.0;
    for (int i = 0; i < kDraws; ++i) {
        const auto goals = static_cast<double>(random.poisson(kLambda));
        sum += goals;
        sumOfSquares += goals * goals;
    }
    const double mean = sum / kDraws;
    const double variance = sumOfSquares / kDraws - mean * mean;

    EXPECT_NEAR(mean, kLambda, 0.02);      // a Poisson variable has mean lambda ...
    EXPECT_NEAR(variance, kLambda, 0.03);  // ... and variance lambda
}

TEST(Random, PoissonFrequencyOfZeroMatchesTheFormula) {
    Random random(99);
    constexpr double kLambda = 1.2;
    constexpr int kDraws = 200'000;

    int zeros = 0;
    for (int i = 0; i < kDraws; ++i) {
        if (random.poisson(kLambda) == 0) {
            ++zeros;
        }
    }
    EXPECT_NEAR(static_cast<double>(zeros) / kDraws, std::exp(-kLambda), 0.005);  // about 0.301
}

TEST(Random, PoissonWithLambdaZeroIsAlwaysZero) {
    Random random(5);
    for (int i = 0; i < 1000; ++i) {
        ASSERT_EQ(random.poisson(0.0), 0);
    }
}

TEST(Random, PoissonThrowsOnNegativeLambda) {
    Random random(5);
    EXPECT_THROW((void)random.poisson(-1.0), std::invalid_argument);
}

// ---------------------------------------------------------------- seeds for threads

TEST(DeriveSeed, IsDeterministic) {
    EXPECT_EQ(deriveSeed(42, 3), deriveSeed(42, 3));
}

TEST(DeriveSeed, NeighbouringStreamsGetVeryDifferentSeeds) {
    const auto a = deriveSeed(42, 0);
    const auto b = deriveSeed(42, 1);
    EXPECT_NE(a, b);
    // Well mixed: roughly half of the 64 bits differ (not just the last one)
    EXPECT_GT(std::popcount(a ^ b), 16);
}

TEST(DeriveSeed, ManyStreamsAreAllDifferent) {
    std::vector<std::uint64_t> seeds;
    for (std::uint64_t stream = 0; stream < 1000; ++stream) {
        seeds.push_back(deriveSeed(7, stream));
    }
    std::ranges::sort(seeds);
    EXPECT_EQ(std::ranges::adjacent_find(seeds), seeds.end());
}

// ---------------------------------------------------------------- PoissonSampler

using matchday::domain::PoissonSampler;

// The simulator switched from Random::poisson to PoissonSampler for speed;
// it must not change a single number.
TEST(PoissonSampler, GivesExactlyTheSameNumbersAsRandomPoisson) {
    for (const double lambda : {0.0, 0.3, 1.4, 2.7, 6.0, 30.0}) {
        Random viaPoisson(77);
        Random viaSampler(77);
        const PoissonSampler sampler(lambda);
        for (int i = 0; i < 100'000; ++i) {
            ASSERT_EQ(viaPoisson.poisson(lambda), sampler.sample(viaSampler))
                << "lambda " << lambda << ", draw " << i;
        }
    }
}

TEST(PoissonSampler, ThrowsOnNegativeLambda) {
    EXPECT_THROW(PoissonSampler(-0.5), std::invalid_argument);
}
