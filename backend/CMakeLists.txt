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
    
target_include_directories(matchday PRIVATE src)

target_compile_definitions(matchday PRIVATE
    MATCHDAY_VERSION="${PROJECT_VERSION}")

target_link_libraries(matchday PRIVATE Drogon::Drogon)