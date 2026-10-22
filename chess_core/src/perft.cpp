#include "chess/perft.hpp"

#include <algorithm>
#include <atomic>
#include <thread>

#include "chess/movegen.hpp"

namespace chess
{

std::uint64_t perft(Position& pos, int depth)
{
    if (depth <= 0)
        return 1;

    MoveList moves;
    generate(pos, moves);
    if (depth == 1)
        return moves.size();

    std::uint64_t nodes = 0;
    for (Move m : moves)
    {
        pos.make_move(m);
        nodes += perft(pos, depth - 1);
        pos.unmake_move(m);
    }
    return nodes;
}

std::uint64_t perft_parallel(const Position& root, int depth, unsigned threads)
{
    if (depth <= 2)
    {
        Position copy = root;
        return perft(copy, depth);
    }

    const MoveList moves = legal_moves(root);
    if (threads == 0)
        threads = std::max(1u, std::thread::hardware_concurrency());
    threads = std::min<unsigned>(threads, static_cast<unsigned>(moves.size()));

    std::atomic<std::size_t> next{0};
    std::atomic<std::uint64_t> total{0};
    {
        std::vector<std::jthread> workers;
        for (unsigned t = 0; t < threads; ++t)
        {
            workers.emplace_back([&] {
                Position pos = root;
                std::uint64_t local = 0;
                for (std::size_t i = next++; i < moves.size(); i = next++)
                {
                    pos.make_move(moves[i]);
                    local += perft(pos, depth - 1);
                    pos.unmake_move(moves[i]);
                }
                total += local;
            });
        }
    }
    return total;
}

std::vector<DivideEntry> divide(Position& pos, int depth)
{
    std::vector<DivideEntry> result;
    for (Move m : legal_moves(pos))
    {
        pos.make_move(m);
        result.push_back({m, perft(pos, depth - 1)});
        pos.unmake_move(m);
    }
    return result;
}

PerftStats& PerftStats::operator+=(const PerftStats& o)
{
    nodes += o.nodes;
    captures += o.captures;
    en_passants += o.en_passants;
    castles += o.castles;
    promotions += o.promotions;
    checks += o.checks;
    discovered_checks += o.discovered_checks;
    double_checks += o.double_checks;
    checkmates += o.checkmates;
    return *this;
}

namespace
{

void perft_stats_impl(Position& pos, int depth, PerftStats& stats)
{
    MoveList moves;
    generate(pos, moves);
    for (Move m : moves)
    {
        if (depth > 1)
        {
            pos.make_move(m);
            perft_stats_impl(pos, depth - 1, stats);
            pos.unmake_move(m);
            continue;
        }

        ++stats.nodes;
        stats.captures += m.is_capture();
        stats.en_passants += m.is_en_passant();
        stats.castles += m.is_castle();
        stats.promotions += m.is_promotion();

        pos.make_move(m);
        if (pos.in_check())
        {
            ++stats.checks;
            const Bitboard checkers = pos.checkers();
            if (more_than_one(checkers))
                ++stats.double_checks;
            // A discovered check is given by a piece other than the one that moved
            // (CPW counts double checks with a discovery here too).
            else if (!test(checkers, m.to()))
                ++stats.discovered_checks;
            if (legal_moves(pos).empty())
                ++stats.checkmates;
        }
        pos.unmake_move(m);
    }
}

} // namespace

PerftStats perft_stats(Position& pos, int depth)
{
    PerftStats stats;
    if (depth <= 0)
    {
        stats.nodes = 1;
        return stats;
    }
    perft_stats_impl(pos, depth, stats);
    return stats;
}

} // namespace chess
