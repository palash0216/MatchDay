cmake_minimum_required(VERSION 3.21)

project(matchday
    VERSION 0.1.0
    DESCRIPTION "Matchday backend"
    LANGUAGES CXX)

set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(matchday
    src/main.cpp)

target_compile_features(matchday PRIVATE cxx_std_20)