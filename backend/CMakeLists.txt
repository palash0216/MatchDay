cmake_minimum_required(VERSION 3.21)

project(matchday
    VERSION 0.1.0
    DESCRIPTION "Matchday backend"
    LANGUAGES CXX)

option(MATCHDAY_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" ON)

find_package(Drogon CONFIG REQUIRED)
find_package(PostgreSQL REQUIRED)
find_package(Threads REQUIRED)  # std::jthread in the season simulator

# Settings every Matchday target shares: C++20, include path, warnings.
function(matchday_configure_target target)
    set_target_properties(${target} PROPERTIES
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF)
    target_include_directories(${target} PRIVATE ${PROJECT_SOURCE_DIR}/src)
    target_compile_options(${target} PRIVATE
        -Wall -Wextra -Wpedantic -Wshadow -Wconversion
        $<$<BOOL:${MATCHDAY_WARNINGS_AS_ERRORS}>:-Werror>)
endfunction()

# --- Library: database migrations (no HTTP; reused by tools and, later, tests)
add_library(matchday_db STATIC
    src/db/Migrator.cpp)
matchday_configure_target(matchday_db)
target_link_libraries(matchday_db PRIVATE PostgreSQL::PostgreSQL)

# --- Library: pure domain logic (no HTTP, no SQL, no Drogon) — easy to unit-test
add_library(matchday_domain STATIC
    src/domain/LeagueTable.cpp
    src/domain/FixtureGenerator.cpp
    src/domain/EloRating.cpp
    src/domain/GoalModel.cpp
    src/domain/Random.cpp
    src/domain/SeasonSimulator.cpp)
matchday_configure_target(matchday_domain)
target_link_libraries(matchday_domain PUBLIC Threads::Threads)

# --- Executable: the HTTP server
# --- Library: everything behind main() — controllers, services, repositories.
# A library (not part of the executable) so the integration tests can link the SAME code.
add_library(matchday_app STATIC
    src/app/Application.cpp
    src/api/HealthController.cpp
    src/api/ClubController.cpp
    src/api/SeasonController.cpp
    src/api/SimulationController.cpp
    src/repository/ClubRepository.cpp
    src/repository/SeasonRepository.cpp
    src/repository/SimulationRepository.cpp
    src/service/SeasonService.cpp
    src/service/SimulationService.cpp)
matchday_configure_target(matchday_app)
target_compile_definitions(matchday_app PUBLIC
    MATCHDAY_VERSION="${PROJECT_VERSION}")
target_link_libraries(matchday_app PUBLIC matchday_domain Drogon::Drogon)

# --- Executable: only main() — configuration and wiring
add_executable(matchday
    src/main.cpp)
matchday_configure_target(matchday)
target_link_libraries(matchday PRIVATE matchday_app)

# --- Executable: the migration runner
add_executable(matchday-migrate
    src/tools/migrate_main.cpp)
matchday_configure_target(matchday-migrate)
target_link_libraries(matchday-migrate PRIVATE matchday_db)

# --- Tests (GoogleTest + CTest)
enable_testing()
add_subdirectory(tests)

option(MATCHDAY_BUILD_BENCHMARKS "Build the Google Benchmark microbenchmarks" OFF)
if(MATCHDAY_BUILD_BENCHMARKS)
    add_subdirectory(benchmarks)
endif()
