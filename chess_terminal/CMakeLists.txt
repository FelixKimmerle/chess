add_executable(chess_terminal
    src/main.cpp
    src/render.cpp
    src/interactive.cpp
    src/uci.cpp)
target_link_libraries(chess_terminal PRIVATE chess::core)
chess_set_warnings(chess_terminal)
