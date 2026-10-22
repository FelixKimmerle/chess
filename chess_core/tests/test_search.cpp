#include <doctest/doctest.h>

#include "chess/notation.hpp"
#include "chess/search.hpp"

using namespace chess;

namespace
{

SearchResult search_fen(const char* fen, int depth)
{
    auto pos = Position::from_fen(fen);
    REQUIRE(pos);
    Searcher searcher(8);
    SearchLimits limits;
    limits.depth = depth;
    return searcher.search(*pos, limits);
}

} // namespace

TEST_CASE("search: finds mate in one")
{
    const auto r = search_fen("rnbqkbnr/pppp1ppp/8/4p3/6P1/5P2/PPPPP2P/RNBQKBNR b KQkq - 0 2", 4);
    CHECK(to_uci(r.best) == "d8h4");
    CHECK(is_mate_score(r.info.score));
    CHECK(mate_in(r.info.score) == 1);
}

TEST_CASE("search: finds mate in two")
{
    // 1. Kb6 Kb8 2. Rh8#  (verified with python-chess)
    const auto r = search_fen("k7/8/2K5/8/8/8/8/7R w - - 0 1", 6);
    CHECK(mate_in(r.info.score) == 2);
}

TEST_CASE("search: wins hanging queen")
{
    const auto r = search_fen("4k3/8/8/3q4/8/8/8/3RK3 w - - 0 1", 5);
    CHECK(to_uci(r.best) == "d1d5");
}

TEST_CASE("search: respects stop and limits")
{
    Position pos;
    Searcher searcher(8);
    SearchLimits limits;
    limits.nodes = 20000;
    const auto r = searcher.search(pos, limits);
    CHECK(r.best);
    CHECK(r.info.nodes < 40000);

    // No legal moves: no best move.
    auto mated = Position::from_fen("rnb1kbnr/pppp1ppp/8/4p3/6Pq/5P2/PPPPP2P/RNBQKBNR w KQkq - 1 3");
    REQUIRE(mated);
    CHECK_FALSE(searcher.search(*mated, limits).best);
}
