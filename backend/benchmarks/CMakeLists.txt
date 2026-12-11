# Microbenchmarks (Google Benchmark). Only meaningful in a Release build:
#   cmake --preset release -DMATCHDAY_BUILD_BENCHMARKS=ON
#   cmake --build --preset release
#   ./build/release/benchmarks/matchday_benchmarks
find_package(benchmark CONFIG REQUIRED)

add_executable(matchday_benchmarks
    DomainBenchmarks.cpp
)
matchday_configure_target(matchday_benchmarks)
target_link_libraries(matchday_benchmarks PRIVATE matchday_domain benchmark::benchmark_main)
