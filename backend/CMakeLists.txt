cmake_minimum_required(VERSION 3.21)

project(matchday
    VERSION 0.1.0
    DESCRIPTION "Matchday backend"
    LANGUAGES CXX)

find_package(Drogon CONFIG REQUIRED)

add_executable(matchday
    src/main.cpp
    src/api/HealthController.cpp)

set_target_properties(matchday PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF)

option(MATCHDAY_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" ON)

target_compile_options(matchday PRIVATE
    -Wall -Wextra -Wpedantic -Wshadow -Wconversion
    $<$<BOOL:${MATCHDAY_WARNINGS_AS_ERRORS}>:-Werror>)
        
target_include_directories(matchday PRIVATE src)

target_compile_definitions(matchday PRIVATE
    MATCHDAY_VERSION="${PROJECT_VERSION}")

target_link_libraries(matchday PRIVATE Drogon::Drogon)