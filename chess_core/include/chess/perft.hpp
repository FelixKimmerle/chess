#pragma once

#include <cstdint>
#include <vector>

#include "chess/move.hpp"
#include "chess/position.hpp"

namespace chess
{

// Leaf node count of the legal move tree (bulk counted at depth 1).
std::uint64_t perft(Position& pos, int depth);

// Same as perft() but splits the root moves over `threads` worker threads
// (0 = std::thread::hardware_concurrency()).
std::uint64_t perft_parallel(const Position& pos, int depth, unsigned threads = 0);

struct DivideEntry
{
    Move move;
    std::uint64_t nodes;
};

// Per root move node counts - the usual tool to bisect move generator bugs.
std::vector<DivideEntry> divide(Position& pos, int depth);

// Leaf statistics as listed on https://www.chessprogramming.org/Perft_Results
struct PerftStats
{
    std::uint64_t nodes = 0;
    std::uint64_t captures = 0;
    std::uint64_t en_passants = 0;
    std::uint64_t castles = 0;
    std::uint64_t promotions = 0;
    std::uint64_t checks = 0;
    std::uint64_t discovered_checks = 0;
    std::uint64_t double_checks = 0;
    std::uint64_t checkmates = 0;

    PerftStats& operator+=(const PerftStats& o);
};

// Slow (no bulk counting), only meant for verification.
PerftStats perft_stats(Position& pos, int depth);

} // namespace chess
