#include <doctest/doctest.h>

#include "chess/movegen.hpp"
#include "chess/position.hpp"

using namespace chess;

namespace
{

// Recursively verifies that the incrementally updated hash always equals a
// hash computed from scratch (via a FEN round trip).
void check_hash_consistency(Position& pos, int depth)
{
    const auto fresh = Position::from_fen(pos.fen());
    REQUIRE(fresh);
    REQUIRE(fresh->hash() == pos.hash());
    if (depth == 0)
        return;
    for (Move m : legal_moves(pos))
    {
        pos.make_move(m);
        check_hash_consistency(pos, depth - 1);
        pos.unmake_move(m);
    }
}

} // namespace

TEST_CASE("fen round trip")
{
    for (const char* fen : {
             "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
             "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
             "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8",
             "8/8/1k6/2b5/2pP4/8/5K2/8 b - d3 0 1",
         })
    {
        auto pos = Position::from_fen(fen);
        REQUIRE(pos);
        CHECK(pos->fen() == fen);
    }
}

TEST_CASE("fen: en passant square is dropped when no capture is possible")
{
    auto pos = Position::from_fen("rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq e3 0 1");
    REQUIRE(pos);
    CHECK(pos->ep_square() == NoSquare);
}

TEST_CASE("fen: invalid input is rejected")
{
    CHECK_FALSE(Position::from_fen(""));
    CHECK_FALSE(Position::from_fen("8/8/8/8/8/8/8/8 w - - 0 1"));                               // no kings
    CHECK_FALSE(Position::from_fen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBN w KQkq - 0 1")); // short rank
    CHECK_FALSE(Position::from_fen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR x KQkq - 0 1"));
    CHECK_FALSE(Position::from_fen("4k3/8/8/8/8/8/8/4K2r b - - 0 1")); // side not to move in check
    CHECK_FALSE(Position::from_fen("P3k3/8/8/8/8/8/8/4K3 w - - 0 1")); // pawn on last rank
}

TEST_CASE("incremental hash matches recomputed hash")
{
    auto pos = Position::from_fen("r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1");
    REQUIRE(pos);
    check_hash_consistency(*pos, 3);
}

TEST_CASE("repetition and draw detection")
{
    Position pos;
    const Move moves[] = {Move(G1, F3), Move(G8, F6), Move(F3, G1), Move(F6, G8)};
    for (int round = 0; round < 2; ++round)
    {
        CHECK_FALSE(pos.is_repetition(2));
        for (Move m : moves)
            pos.make_move(m);
        CHECK(pos.is_repetition(1));
    }
    CHECK(pos.is_repetition(2));

    CHECK(Position::from_fen("4k3/8/8/8/8/8/8/4K3 w - - 0 1")->is_insufficient_material());
    CHECK(Position::from_fen("4k3/8/8/8/8/8/8/2B1K3 w - - 0 1")->is_insufficient_material());
    CHECK(Position::from_fen("4kb2/8/8/8/8/8/8/2B1K3 w - - 0 1")->is_insufficient_material());
    CHECK_FALSE(Position::from_fen("4k1b1/8/8/8/8/8/8/2B1K3 w - - 0 1")->is_insufficient_material());
    CHECK_FALSE(Position::from_fen("4k3/8/8/8/8/8/8/1NB1K3 w - - 0 1")->is_insufficient_material());
    CHECK_FALSE(Position::from_fen("4k3/8/8/8/8/8/P7/4K3 w - - 0 1")->is_insufficient_material());
}

TEST_CASE("null move restores the position")
{
    auto pos = Position::from_fen("rnbqkbnr/ppp1pppp/8/8/3pP3/8/PPPP1PPP/RNBQKBNR w KQkq - 0 3");
    REQUIRE(pos);
    pos->make_move(Move(C2, C4, Move::DoublePush));
    const std::string fen = pos->fen();
    const Key key = pos->hash();
    CHECK(pos->ep_square() == C3);
    pos->make_null_move();
    CHECK(pos->ep_square() == NoSquare);
    CHECK(pos->side_to_move() == White);
    pos->unmake_null_move();
    CHECK(pos->fen() == fen);
    CHECK(pos->hash() == key);
}
