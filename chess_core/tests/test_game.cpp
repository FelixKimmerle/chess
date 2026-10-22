#include <doctest/doctest.h>

#include "chess/game.hpp"

using namespace chess;

TEST_CASE("game: play, undo and redo")
{
    Game game;
    CHECK(game.legal_moves().size() == 20);
    REQUIRE(game.play("e4"));
    REQUIRE(game.play("e7e5"));
    REQUIRE(game.play("Nf3"));
    CHECK_FALSE(game.play("Ke3")); // illegal
    CHECK(game.history().size() == 3);
    CHECK(game.history()[2].san == "Nf3");

    CHECK(game.undo());
    CHECK(game.undo());
    CHECK(game.can_redo());
    CHECK(game.redo());
    CHECK(game.history().back().san == "e5");
    CHECK(game.redo());
    CHECK(game.history().back().san == "Nf3");
    CHECK_FALSE(game.redo());

    // Playing a different move discards the redo line.
    CHECK(game.undo());
    REQUIRE(game.play("Nc3"));
    CHECK_FALSE(game.can_redo());
    CHECK(game.pgn_movetext() == "1. e4 e5 2. Nc3 *");
}

TEST_CASE("game: checkmate ends the game")
{
    Game game;
    for (const char* m : {"f3", "e5", "g4", "Qh4#"})
        REQUIRE(game.play(m));
    CHECK(game.status().result == GameResult::BlackWins);
    CHECK(game.status().reason == GameEndReason::Checkmate);
    CHECK_FALSE(game.play("a3"));
    CHECK(game.pgn_movetext() == "1. f3 e5 2. g4 Qh4# 0-1");
}

TEST_CASE("game: stalemate, repetition and material draws")
{
    auto stalemate = Game::from_fen("7k/5Q2/6K1/8/8/8/8/8 b - - 0 1");
    REQUIRE(stalemate);
    CHECK(stalemate->status().reason == GameEndReason::Stalemate);

    Game game;
    for (int i = 0; i < 2; ++i)
        for (const char* m : {"Nf3", "Nf6", "Ng1", "Ng8"})
            REQUIRE(game.play(m));
    CHECK(game.status().reason == GameEndReason::ThreefoldRepetition);

    auto bare = Game::from_fen("4k3/8/8/8/8/8/8/3QK3 b - - 0 1");
    REQUIRE(bare);
    CHECK_FALSE(bare->play("Kd8")); // d8 is covered by the queen
    REQUIRE(bare->play("Kf7"));
    CHECK(bare->status().result == GameResult::Ongoing);
}

TEST_CASE("game: custom start position in pgn")
{
    auto game = Game::from_fen("4k3/8/8/8/8/8/8/R3K3 b Q - 0 1");
    REQUIRE(game);
    REQUIRE(game->play("Kd7"));
    REQUIRE(game->play("O-O-O+"));
    CHECK(game->pgn_movetext() == "1... Kd7 2. O-O-O+ *");
    CHECK(game->pgn().find("[FEN \"4k3/8/8/8/8/8/8/R3K3 b Q - 0 1\"]") != std::string::npos);
}
