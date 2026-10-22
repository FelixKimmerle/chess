add_library(chess_core
    src/attacks.cpp
    src/position.cpp
    src/movegen.cpp
    src/perft.cpp
    src/notation.cpp
    src/game.cpp
    src/eval.cpp
    src/search.cpp)
add_library(chess::core ALIAS chess_core)

target_include_directories(chess_core PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)
target_compile_features(chess_core PUBLIC cxx_std_23)
chess_set_warnings(chess_core)

find_package(Threads REQUIRED)
target_link_libraries(chess_core PUBLIC Threads::Threads)

# PEXT changes inline code in attacks.hpp, so it must be PUBLIC.
if(CHESS_USE_PEXT)
    target_compile_definitions(chess_core PUBLIC CHESS_USE_PEXT)
    if(NOT MSVC)
        target_compile_options(chess_core PUBLIC -mbmi2)
    endif()
endif()

if(CHESS_NATIVE AND NOT MSVC)
    target_compile_options(chess_core PUBLIC -march=native)
endif()
