add_executable(chess_tests
    test_main.cpp
    test_position.cpp
    test_perft.cpp
    test_notation.cpp
    test_game.cpp
    test_search.cpp)
target_link_libraries(chess_tests PRIVATE chess::core doctest::doctest)
chess_set_warnings(chess_tests)

# The deep perft suite is a separate test labelled "slow" (skip with ctest -LE slow).
add_test(NAME chess_tests COMMAND chess_tests -tce=*deep*)
add_test(NAME chess_perft_deep COMMAND chess_tests -tc=*deep*)
set_tests_properties(chess_perft_deep PROPERTIES LABELS slow)
