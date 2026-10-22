cmake_minimum_required(VERSION 3.25)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

project(chess
    VERSION 0.1.0
    DESCRIPTION "Bitboard chess engine with terminal and ImGui frontends"
    LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(CHESS_BUILD_TERMINAL "Build the terminal frontend" ON)
option(CHESS_BUILD_UI       "Build the ImGui (SDL3 + Vulkan) frontend" ON)
option(CHESS_BUILD_TESTS    "Build the unit / perft tests" ON)
option(CHESS_NATIVE         "Compile with -march=native" OFF)
option(CHESS_USE_PEXT       "Use BMI2 PEXT for slider attacks (needs a BMI2 capable CPU)" OFF)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(CompilerWarnings)
include(Dependencies)

add_subdirectory(chess_core)

if(CHESS_BUILD_TERMINAL)
    add_subdirectory(chess_terminal)
endif()

if(CHESS_BUILD_UI)
    add_subdirectory(chess_ui)
endif()

if(CHESS_BUILD_TESTS)
    enable_testing()
    add_subdirectory(chess_core/tests)
endif()
