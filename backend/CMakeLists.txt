cmake_minimum_required(VERSION 3.21)

project(matchday
    VERSION 0.8.0
    DESCRIPTION "Matchday backend"
    LANGUAGES CXX)

option(MATCHDAY_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" ON)
option(MATCHDAY_COVERAGE "Instrument the code to measure test coverage (gcov)" OFF)

find_package(Drogon CONFIG REQUIRED)
find_package(PostgreSQL REQUIRED)
find_package(Threads REQUIRED)
find_package(jwt-cpp CONFIG REQUIRED)  # JSON Web Tokens (header-only, uses OpenSSL)

# libsodium (password hashing). vcpkg ships a CMake config ("unofficial-sodium");
# Linux distribution packages only have pkg-config -> fall back to that.
find_package(unofficial-sodium CONFIG QUIET)
if(TARGET unofficial-sodium::sodium)
    set(MATCHDAY_SODIUM unofficial-sodium::sodium)
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(SODIUM REQUIRED IMPORTED_TARGET libsodium)
    set(MATCHDAY_SODIUM PkgConfig::SODIUM)
endif()  # std::jthread in the season simulator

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
    # --coverage: the compiler adds counters to every line/branch; running the tests
    # writes them to .gcda files, which gcovr turns into a report. -O0 keeps the
    # counted lines identical to the source lines. -fprofile-update=atomic: the
    # simulator and Drogon run on many threads; plain counters would race and
    # produce garbage (negative hit counts).
    if(MATCHDAY_COVERAGE)
        target_compile_options(${target} PRIVATE --coverage -O0 -fprofile-update=atomic)
        target_link_options(${target} PRIVATE --coverage)
    endif()
endfunction()

# --- Library: importing external data (Phase 8) ----------------------------------
add_library(matchday_importer STATIC
    src/importer/Importer.cpp
    src/importer/ImportRepository.cpp
    src/importer/OpenLigaDbParser.cpp
    src/importer/OpenLigaDbSource.cpp
    src/importer/RetryPolicy.cpp
    src/importer/SafeHttpClient.cpp)
matchday_configure_target(matchday_importer)
target_link_libraries(matchday_importer PUBLIC Drogon::Drogon)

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
# --- Library: security building blocks (no HTTP, no database)
add_library(matchday_security STATIC
    src/security/ClientIp.cpp
    src/security/PasswordHasher.cpp
    src/security/RateLimiter.cpp
    src/security/TokenService.cpp)
matchday_configure_target(matchday_security)
# Drogon::Drogon only for jsoncpp, which jwt-cpp uses as its JSON library here
target_link_libraries(matchday_security PRIVATE ${MATCHDAY_SODIUM} jwt-cpp::jwt-cpp Drogon::Drogon)
# Same as the vcpkg build of jwt-cpp: no bundled picojson
target_compile_definitions(matchday_security PRIVATE JWT_DISABLE_PICOJSON)

# --- Library: everything behind main() — controllers, services, repositories.
# A library (not part of the executable) so the integration tests can link the SAME code.
add_library(matchday_app STATIC
    src/app/Application.cpp
    src/app/SchemaCheck.cpp
    src/api/AuthController.cpp
    src/api/Authenticator.cpp
    src/api/HealthController.cpp
    src/api/ImportController.cpp
    src/api/MeController.cpp
    src/api/ClubController.cpp
    src/api/ErrorMapping.cpp
    src/api/SeasonController.cpp
    src/api/SimulationController.cpp
    src/api/UserController.cpp
    src/repository/ClubRepository.cpp
    src/repository/SeasonRepository.cpp
    src/repository/SimulationRepository.cpp
    src/repository/UserRepository.cpp
    src/service/AuthService.cpp
    src/service/ImportService.cpp
    src/service/SeasonService.cpp
    src/service/SimulationService.cpp
    src/service/UserService.cpp)
matchday_configure_target(matchday_app)
# The newest migration this code needs: highest V###__*.sql in db/migrations.
# CONFIGURE_DEPENDS: a new migration file re-runs this at the next build.
file(GLOB MATCHDAY_MIGRATION_FILES CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/db/migrations/V*__*.sql")
set(MATCHDAY_SCHEMA_VERSION 0)
foreach(migration IN LISTS MATCHDAY_MIGRATION_FILES)
    get_filename_component(migration_name "${migration}" NAME)
    if(migration_name MATCHES "^V0*([0-9]+)__")
        if(CMAKE_MATCH_1 GREATER MATCHDAY_SCHEMA_VERSION)
            set(MATCHDAY_SCHEMA_VERSION ${CMAKE_MATCH_1})
        endif()
    endif()
endforeach()
message(STATUS "Matchday needs database schema V${MATCHDAY_SCHEMA_VERSION}")

target_compile_definitions(matchday_app PUBLIC
    MATCHDAY_VERSION="${PROJECT_VERSION}"
    MATCHDAY_SCHEMA_VERSION=${MATCHDAY_SCHEMA_VERSION})
target_link_libraries(matchday_app PUBLIC matchday_domain matchday_security matchday_importer Drogon::Drogon)

# --- Executable: only main() — configuration and wiring
add_executable(matchday
    src/main.cpp)
matchday_configure_target(matchday)
target_link_libraries(matchday PRIVATE matchday_app)

# --- Executable: the migration runner
add_executable(matchday-admin
    src/tools/admin_main.cpp)
matchday_configure_target(matchday-admin)
target_link_libraries(matchday-admin PRIVATE matchday_app)

add_executable(matchday-migrate
    src/tools/migrate_main.cpp)
matchday_configure_target(matchday-migrate)
target_link_libraries(matchday-migrate PRIVATE matchday_db)

# --- Tests (GoogleTest + CTest). OFF in the Docker image: it needs only the programs.
option(MATCHDAY_BUILD_TESTS "Build the unit and integration tests" ON)
if(MATCHDAY_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

option(MATCHDAY_BUILD_BENCHMARKS "Build the Google Benchmark microbenchmarks" OFF)
if(MATCHDAY_BUILD_BENCHMARKS)
    add_subdirectory(benchmarks)
endif()

# --- Install: the layout of the Docker image (cmake --install build --prefix /app)
#   bin/        matchday, matchday-admin, matchday-migrate
#   db/migrations/   the SQL files matchday-migrate applies
#   config/config.json   non-secret defaults (listener, threads, log level)
install(TARGETS matchday matchday-admin matchday-migrate RUNTIME DESTINATION bin)
install(DIRECTORY db/migrations DESTINATION db FILES_MATCHING PATTERN "V*__*.sql")
install(FILES config/config.json DESTINATION config)
