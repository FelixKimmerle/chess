#include <doctest/doctest.h>

#include <cstdint>
#include <string_view>
#include <vector>

#include "chess/perft.hpp"
#include "chess/position.hpp"

using namespace chess;

namespace
{

struct PerftCase
{
    std::string_view name;
    std::string_view fen;
    std::vector<std::uint64_t> nodes; // nodes[d - 1] = perft(d)
};

// https://www.chessprogramming.org/Perft_Results
// plus the well known edge case collection by Martin Sedlak / Peter Ellis Jones.
const std::vector<PerftCase> Cases = {
    {"startpos",
     "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
     {20, 400, 8902, 197281, 4865609, 119060324}},
    {"kiwipete",
     "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
     {48, 2039, 97862, 4085603, 193690690}},
    {"position3", "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1", {14, 191, 2812, 43238, 674624, 11030083, 178633661}},
    {"position4", "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1", {6, 264, 9467, 422333, 15833292}},
    {"position4 mirrored",
     "r2q1rk1/pP1p2pp/Q4n2/bbp1p3/Np6/1B3NBn/pPPP1PPP/R3K2R b KQ - 0 1",
     {6, 264, 9467, 422333, 15833292}},
    {"position5", "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8", {44, 1486, 62379, 2103487, 89941194}},
    {"position6",
     "r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10",
     {46, 2079, 89890, 3894594, 164075551}},
    {"illegal ep move #1", "3k4/3p4/8/K1P4r/8/8/8/8 b - - 0 1", {18, 92, 1670, 10138, 185429, 1134888}},
    {"illegal ep move #2", "8/8/4k3/8/2p5/8/B2P2K1/8 w - - 0 1", {13, 102, 1266, 10276, 135655, 1015133}},
    {"ep capture checks opponent", "8/8/1k6/2b5/2pP4/8/5K2/8 b - d3 0 1", {15, 126, 1928, 13931, 206379, 1440467}},
    {"short castling gives check", "5k2/8/8/8/8/8/8/4K2R w K - 0 1", {15, 66, 1198, 6399, 120330, 661072}},
    {"long castling gives check", "3k4/8/8/8/8/8/8/R3K3 w Q - 0 1", {16, 71, 1286, 7418, 141077, 803711}},
    {"castle rights", "r3k2r/1b4bq/8/8/8/8/7B/R3K2R w KQkq - 0 1", {26, 1141, 27826, 1274206}},
    {"castling prevented", "r3k2r/8/3Q4/8/8/5q2/8/R3K2R b KQkq - 0 1", {44, 1494, 50509, 1720476}},
    {"promote out of check", "2K2r2/4P3/8/8/8/8/8/3k4 w - - 0 1", {11, 133, 1442, 19174, 266199, 3821001}},
    {"discovered check", "8/8/1P2K3/8/2n5/1q6/8/5k2 b - - 0 1", {29, 165, 5160, 31961, 1004658}},
    {"promote to give check", "4k3/1P6/8/8/8/8/K7/8 w - - 0 1", {9, 40, 472, 2661, 38983, 217342}},
    {"under promote to give check", "8/P1k5/K7/8/8/8/8/8 w - - 0 1", {6, 27, 273, 1329, 18135, 92683}},
    {"self stalemate", "K1k5/8/P7/8/8/8/8/8 w - - 0 1", {2, 6, 13, 63, 382, 2217}},
    {"stalemate & checkmate #1", "8/k1P5/8/1K6/8/8/8/8 w - - 0 1", {10, 25, 268, 926, 10857, 43261, 567584}},
    {"stalemate & checkmate #2", "8/8/2k5/5q2/5n2/8/5K2/8 b - - 0 1", {37, 183, 6559, 23527}},
};

void run_cases(std::uint64_t max_nodes)
{
    for (const auto& c : Cases)
    {
        auto pos = Position::from_fen(c.fen);
        REQUIRE_MESSAGE(pos.has_value(), c.name);
        for (std::size_t d = 0; d < c.nodes.size(); ++d)
        {
            if (c.nodes[d] > max_nodes)
                break;
            const int depth = static_cast<int>(d + 1);
            CAPTURE(c.name);
            CAPTURE(depth);
            const std::string fen_before = pos->fen();
            CHECK(perft(*pos, depth) == c.nodes[d]);
            // make/unmake must restore the position exactly
            CHECK(pos->fen() == fen_before);
        }
    }
}

} // namespace

TEST_CASE("perft: suite up to 5M nodes")
{
    run_cases(5'000'000);
}

TEST_CASE("perft deep: full suite")
{
    for (const auto& c : Cases)
    {
        auto pos = Position::from_fen(c.fen);
        REQUIRE(pos.has_value());
        const int depth = static_cast<int>(c.nodes.size());
        CAPTURE(c.name);
        CHECK(perft_parallel(*pos, depth) == c.nodes.back());
    }
}

TEST_CASE("perft: parallel matches serial")
{
    auto pos = Position::from_fen(Cases[1].fen);
    REQUIRE(pos);
    CHECK(perft_parallel(*pos, 4) == 4085603);
}

TEST_CASE("perft: detailed statistics match chessprogramming.org")
{
    SUBCASE("startpos depth 4")
    {
        Position pos;
        const PerftStats s = perft_stats(pos, 4);
        CHECK(s.nodes == 197281);
        CHECK(s.captures == 1576);
        CHECK(s.en_passants == 0);
        CHECK(s.castles == 0);
        CHECK(s.checks == 469);
        CHECK(s.checkmates == 8);
    }
    SUBCASE("kiwipete depth 3")
    {
        auto pos = Position::from_fen(Cases[1].fen);
        const PerftStats s = perft_stats(*pos, 3);
        CHECK(s.nodes == 97862);
        CHECK(s.captures == 17102);
        CHECK(s.en_passants == 45);
        CHECK(s.castles == 3162);
        CHECK(s.promotions == 0);
        CHECK(s.checks == 993);
        CHECK(s.discovered_checks == 0);
        CHECK(s.double_checks == 0);
        CHECK(s.checkmates == 1);
    }
    SUBCASE("position3 depth 5")
    {
        auto pos = Position::from_fen(Cases[2].fen);
        const PerftStats s = perft_stats(*pos, 5);
        CHECK(s.nodes == 674624);
        CHECK(s.captures == 52051);
        CHECK(s.en_passants == 1165);
        CHECK(s.checks == 52950);
        CHECK(s.discovered_checks == 1292);
        CHECK(s.double_checks == 3);
        CHECK(s.checkmates == 0);
    }
}
