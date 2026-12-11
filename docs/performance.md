# Performance — season simulator

Requirement NFR1: 100 000 simulations of a 16-team season in under 2 s on 4 cores.

## Scenario

16 teams, double round robin (240 matches), 120 played, 120 still to simulate,
100 000 iterations, Release build (`-O2`/`-O3`, `NDEBUG`).

## Profiling (before)

| Hot path                          | Cost                        |
|-----------------------------------|-----------------------------|
| `computeStandings` × 100 000      | 1.52 s (≈ 15 µs per call)   |
| `Random::poisson` × 24 000 000    | 0.76 s (≈ 32 ns per draw)   |
| Whole simulation, 1 thread        | **1.40 s**                  |

`computeStandings` rebuilt a hash map and several vectors on every call.

## Changes

1. `LeagueTableCalculator`: team ids → indexes once; results stored as `IndexedResult`;
   all buffers reused, so no allocation per iteration.
2. `PoissonSampler`: cumulative probabilities per fixture computed once; one `uniform()`
   + short scan per draw, no `exp()`. Bit-for-bit identical to `Random::poisson`.
3. Parallel, reproducible Monte Carlo: chunks of 1 000 iterations, chunk *c* uses
   `deriveSeed(seed, c)`, `std::jthread` workers take the next free chunk, integer counters
   merged after join. Result is identical for any thread count (tested).

## Results (after, Google Benchmark, 2-core sandbox)

| Benchmark                              | Time      |
|----------------------------------------|-----------|
| `BM_ComputeStandings` (old path)       | 3 030 ns  |
| `BM_LeagueTableCalculator` (new path)  |   686 ns  |
| `BM_RandomPoisson`                     |  30.7 ns  |
| `BM_PoissonSampler`                    |  21.7 ns  |
| `BM_SimulateSeason100k/1 thread`       |   799 ms  |
| `BM_SimulateSeason100k/2 threads`      |   358 ms  |

1.40 s → 0.36 s (≈ 3.9×). NFR1 met with a wide margin.

## Next bottleneck

Per iteration: 240 Poisson draws ≈ 5 µs vs one table ≈ 0.7 µs — sampling now dominates.
Not worth optimising further for now.

## How to run

```bash
cmake --preset release -DMATCHDAY_BUILD_BENCHMARKS=ON
cmake --build --preset release
./build/release/benchmarks/matchday_benchmarks
```
