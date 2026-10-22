#include <doctest/doctest.h>

#include "chess/movegen.hpp"
#include "chess/notation.hpp"
#include "chess/position.hpp"

using namespace chess;

TEST_CASE("uci round trip for every legal move")
{
    auto pos = Position::from_fen("r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1");
    REQUIRE(pos);
    for (Move m : legal_moves(*pos))
    {
        auto parsed = parse_uci(*pos, to_uci(m));
        REQUIRE(parsed);
        CHECK(*parsed == m);
    }
}

TEST_CASE("san round trip for every legal move")
{
    for (const char* fen : {
             "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
             "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1",
             "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8",
         })
    {
        auto pos = Position::from_fen(fen);
        REQUIRE(pos);
        for (Move m : legal_moves(*pos))
        {
            const std::string san = to_san(*pos, m);
            auto parsed = parse_san(*pos, san);
            CAPTURE(san);
            REQUIRE(parsed);
            CHECK(*parsed == m);
        }
    }
}

TEST_CASE("san formatting")
{
    Position pos;
    CHECK(to_san(pos, Move(G1, F3)) == "Nf3");
    CHECK(to_san(pos, Move(E2, E4, Move::DoublePush)) == "e4");

    // Disambiguation by file, by rank, and promotion with check.
    auto p = Position::from_fen("3k4/1P6/8/8/R6R/8/8/R3K3 w Q - 0 1");
    REQUIRE(p);
    CHECK(to_san(*p, *parse_uci(*p, "h4d4")) == "Rhd4+");
    CHECK(to_san(*p, *parse_uci(*p, "a1a2")) == "R1a2");
    CHECK(to_san(*p, *parse_uci(*p, "b7b8q")) == "b8=Q+");
    CHECK(to_san(*p, *parse_uci(*p, "e1c1")) == "O-O-O+"); // rook lands on d1, checking d8

    // Fool's mate
    auto mate = Position::from_fen("rnbqkbnr/pppp1ppp/8/4p3/6P1/5P2/PPPPP2P/RNBQKBNR b KQkq - 0 2");
    REQUIRE(mate);
    CHECK(to_san(*mate, *parse_san(*mate, "Qh4")) == "Qh4#");
}

TEST_CASE("lenient san parsing")
{
    Position pos;
    CHECK(parse_san(pos, "Ng1f3"));
    CHECK(parse_san(pos, "e2-e4"));
    CHECK(parse_move(pos, "e2e4"));
    CHECK_FALSE(parse_san(pos, "e5"));
    CHECK_FALSE(parse_san(pos, "Nd2"));
    CHECK_FALSE(parse_san(pos, "garbage"));

    auto p = Position::from_fen("4k3/1P6/8/8/8/8/8/4K3 w - - 0 1");
    REQUIRE(p);
    CHECK(parse_san(*p, "b8=N")->promotion_type() == Knight);
    CHECK(parse_san(*p, "b8q")->promotion_type() == Queen);
    CHECK_FALSE(parse_san(*p, "b8")); // promotion piece required
}
