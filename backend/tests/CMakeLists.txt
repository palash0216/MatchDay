find_package(GTest CONFIG REQUIRED)
include(GoogleTest)

add_executable(matchday_tests
    db/MigratorTest.cpp
    domain/LeagueTableTest.cpp
    domain/FixtureGeneratorTest.cpp
    domain/EloRatingTest.cpp
    domain/GoalModelTest.cpp
    domain/RandomTest.cpp
    domain/SeasonSimulatorTest.cpp)
matchday_configure_target(matchday_tests)
target_link_libraries(matchday_tests PRIVATE
    matchday_db
    matchday_domain
    GTest::gtest_main)

# Registers every TEST() with CTest, so `ctest` can run and report them individually
gtest_discover_tests(matchday_tests)
