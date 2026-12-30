find_package(GTest CONFIG REQUIRED)
include(GoogleTest)

# --- Unit tests: pure logic, no Docker, milliseconds -------------------------------
add_executable(matchday_tests
    db/MigratorTest.cpp
    domain/LeagueTableTest.cpp
    domain/FixtureGeneratorTest.cpp
    domain/EloRatingTest.cpp
    domain/GoalModelTest.cpp
    domain/RandomTest.cpp
    domain/SeasonSimulatorTest.cpp
    security/ClientIpTest.cpp
    security/PasswordHasherTest.cpp
    security/TokenServiceTest.cpp
    security/RateLimiterTest.cpp
    importer/StubHttpServer.cpp
    importer/RetryPolicyTest.cpp
    importer/SafeHttpClientTest.cpp
    importer/OpenLigaDbParserTest.cpp
    importer/OpenLigaDbSourceTest.cpp)
matchday_configure_target(matchday_tests)
target_link_libraries(matchday_tests PRIVATE
    matchday_db
    matchday_domain
    matchday_security
    matchday_importer
    jwt-cpp::jwt-cpp
    Drogon::Drogon
    GTest::gtest_main)

# Registers every TEST() with CTest, so `ctest` can run and report them individually.
# The label lets presets pick a group: ctest --preset unit
target_compile_definitions(matchday_tests PRIVATE
    JWT_DISABLE_PICOJSON
    MATCHDAY_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")

gtest_discover_tests(matchday_tests
    PROPERTIES LABELS unit)

# --- Integration tests: real PostgreSQL (matchday_test), later the HTTP server -------
add_executable(matchday_integration_tests
    integration/TestDatabase.cpp
    integration/TestData.cpp
    integration/InfrastructureTest.cpp
    integration/MigratorIntegrationTest.cpp
    integration/ClubRepositoryTest.cpp
    integration/SeasonRepositoryTest.cpp
    integration/SimulationRepositoryTest.cpp
    integration/TestServer.cpp
    integration/ApiTest.cpp
    integration/UserRepositoryTest.cpp
    integration/AuthApiTest.cpp
    integration/AuthorizationApiTest.cpp
    integration/RoleManagementApiTest.cpp
    integration/ErrorMappingTest.cpp
    integration/HardeningApiTest.cpp
    integration/LoginTimingTest.cpp
    integration/AccessMatrixTest.cpp
    integration/ExternalDataSchemaTest.cpp
    integration/ImporterTest.cpp
    integration/ImportApiTest.cpp
    integration/SeasonListApiTest.cpp
    integration/ContainerReadyApiTest.cpp
    integration/SchemaCheckTest.cpp
    integration/ImportShutdownTest.cpp
    integration/GracefulShutdownTest.cpp)
matchday_configure_target(matchday_integration_tests)
target_compile_definitions(matchday_integration_tests PRIVATE
    MATCHDAY_MIGRATIONS_DIR="${PROJECT_SOURCE_DIR}/db/migrations"
    MATCHDAY_ADMIN_BINARY="$<TARGET_FILE:matchday-admin>"
    MATCHDAY_SERVER_BINARY="$<TARGET_FILE:matchday>"
    MATCHDAY_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
    JWT_DISABLE_PICOJSON)
# OpenLigaDbTestData.hpp (recorded responses) lives with the importer unit tests
target_include_directories(matchday_integration_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/importer)
# The CLI and shutdown tests run the real binaries -> build them first
add_dependencies(matchday_integration_tests matchday-admin matchday)
target_link_libraries(matchday_integration_tests PRIVATE
    matchday_app
    matchday_importer
    matchday_db
    jwt-cpp::jwt-cpp
    GTest::gtest_main)

# RUN_SERIAL: all integration tests share one database, so never run two at once.
# SKIP_REGULAR_EXPRESSION: a GTEST_SKIP (no database) shows as "skipped", not "passed".
gtest_discover_tests(matchday_integration_tests
    PROPERTIES
        LABELS integration
        RUN_SERIAL TRUE
        SKIP_REGULAR_EXPRESSION "\\[  SKIPPED \\]")

# --- Live checks against the real OpenLigaDB: run by hand, NOT part of ctest ---------
add_executable(matchday_live_tests live/LiveOpenLigaDbTest.cpp)
matchday_configure_target(matchday_live_tests)
target_link_libraries(matchday_live_tests PRIVATE matchday_importer GTest::gtest_main)
