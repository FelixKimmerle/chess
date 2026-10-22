#include <chrono>
#include <cstdio>
#include <format>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#if defined(_WIN32)
#include <io.h>
#define CHESS_ISATTY(fd) _isatty(fd)
#else
#include <unistd.h>
#define CHESS_ISATTY(fd) isatty(fd)
#endif

#include "chess/notation.hpp"
#include "chess/perft.hpp"
#include "chess/position.hpp"
#include "chess/search.hpp"
#include "interactive.hpp"
#include "uci.hpp"

namespace
{

constexpr std::string_view Usage = R"(usage: chess_terminal [options] [command]

commands:
  (none)                       interactive mode
  uci                          UCI protocol mode (for chess GUIs)
  perft <depth> [fen]          count leaf nodes (multithreaded)
  divide <depth> [fen]         perft per root move
  bench [depth]                fixed depth search benchmark

options:
  --ascii                      letters instead of unicode pieces
  --no-color                   disable ANSI colors
  --flip                       black at the bottom
  -h, --help                   this text
)";

int perft_command(const std::vector<std::string>& args, bool split)
{
    if (args.size() < 2)
    {
        std::cerr << Usage;
        return 1;
    }
    const int depth = std::stoi(args[1]);
    std::string fen;
    for (std::size_t i = 2; i < args.size(); ++i)
        fen += args[i] + " ";
    chess::Position pos;
    if (!fen.empty())
    {
        auto parsed = chess::Position::from_fen(fen);
        if (!parsed)
        {
            std::cerr << "invalid fen: " << parsed.error() << '\n';
            return 1;
        }
        pos = std::move(*parsed);
    }

    const auto t0 = std::chrono::steady_clock::now();
    std::uint64_t nodes = 0;
    if (split)
    {
        for (const auto& [move, count] : chess::divide(pos, depth))
        {
            std::cout << chess::to_uci(move) << ": " << count << '\n';
            nodes += count;
        }
    }
    else
        nodes = chess::perft_parallel(pos, depth);
    const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::cout << std::format("nodes {}\ntime  {:.3f}s\nspeed {:.1f} Mnps\n", nodes, s,
                             s > 0 ? static_cast<double>(nodes) / s / 1e6 : 0.0);
    return 0;
}

int bench_command(const std::vector<std::string>& args)
{
    const int depth = args.size() > 1 ? std::stoi(args[1]) : 10;
    const char* fens[] = {
        "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
        "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
        "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
        "r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10",
        "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8",
    };
    std::uint64_t total_nodes = 0;
    long long total_ms = 0;
    for (const char* fen : fens)
    {
        chess::Searcher searcher(16);
        chess::SearchLimits limits;
        limits.depth = depth;
        const auto result = searcher.search(*chess::Position::from_fen(fen), limits);
        std::cout << std::format("{:6} {:>6} {:>10} nodes {:>6} ms  {}\n", chess::to_uci(result.best),
                                 term::uci_score(result.info.score), result.info.nodes, result.info.time.count(), fen);
        total_nodes += result.info.nodes;
        total_ms += result.info.time.count();
    }
    std::cout << std::format("total {} nodes in {} ms ({} knps)\n", total_nodes, total_ms,
                             total_ms > 0 ? total_nodes / static_cast<std::uint64_t>(total_ms) : 0);
    return 0;
}

} // namespace

int main(int argc, char** argv)
{
    term::RenderOptions options;
    options.color = CHESS_ISATTY(1) != 0;
    std::vector<std::string> args;

    for (int i = 1; i < argc; ++i)
    {
        const std::string_view arg = argv[i];
        if (arg == "--ascii")
            options.unicode = false;
        else if (arg == "--no-color")
            options.color = false;
        else if (arg == "--flip")
            options.flipped = true;
        else if (arg == "-h" || arg == "--help")
        {
            std::cout << Usage;
            return 0;
        }
        else
            args.emplace_back(arg);
    }

    try
    {
        if (args.empty())
            return term::run_interactive(options);
        if (args[0] == "uci" || args[0] == "--uci")
            return term::run_uci(std::cin, std::cout);
        if (args[0] == "perft")
            return perft_command(args, false);
        if (args[0] == "divide")
            return perft_command(args, true);
        if (args[0] == "bench")
            return bench_command(args);
    }
    catch (const std::exception& e)
    {
        std::cerr << "error: " << e.what() << '\n';
        return 1;
    }

    std::cerr << Usage;
    return 1;
}
