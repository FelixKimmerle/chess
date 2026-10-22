#include "interactive.hpp"

#include <chrono>
#include <format>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>

#include "chess/game.hpp"
#include "chess/notation.hpp"
#include "chess/perft.hpp"
#include "chess/search.hpp"
#include "uci.hpp"

namespace term
{

using namespace chess;

namespace
{

constexpr std::string_view HelpText = R"(Enter moves in SAN (Nf3, exd5, O-O, e8=Q) or UCI (g1f3, e7e8q).

Game
  new                    start a new game
  fen [FEN]              print the current FEN, or set up a position
  undo | u, redo         take back / replay a move
  moves                  list the legal moves
  pgn                    print the game as PGN
  flip                   rotate the board

Engine
  go                     let the engine play a move now
  play white|black|both|none
                         choose which side(s) the engine plays
  time <ms>              thinking time per engine move (default 1000)
  depth <n>              fixed search depth instead of time (0 = use time)
  analyze [ms]           show the engine's evaluation and best line

Debugging
  perft <depth>          node count of the move tree (multithreaded)
  divide <depth>         perft per root move
  d                      ascii board with FEN and hash
  uci                    switch to the UCI protocol

  help, quit
)";

class Repl
{
  public:
    explicit Repl(const RenderOptions& options) : options_(options) {}

    int run()
    {
        std::cout << "chess - type 'help' for commands\n\n";
        show();

        std::string line;
        while (true)
        {
            if (engine_to_move())
            {
                engine_move();
                continue;
            }

            std::cout << prompt() << std::flush;
            if (!std::getline(std::cin, line))
                break;

            std::istringstream in(line);
            std::string cmd;
            if (!(in >> cmd))
                continue;

            if (cmd == "quit" || cmd == "exit" || cmd == "q")
                break;
            if (cmd == "uci")
                return run_uci(std::cin, std::cout, "uci");
            handle(cmd, in, line);
        }
        return 0;
    }

  private:
    void handle(const std::string& cmd, std::istringstream& in, const std::string& line)
    {
        if (cmd == "help" || cmd == "?")
            std::cout << HelpText;
        else if (cmd == "new")
        {
            game_.reset();
            searcher_.clear();
            show();
        }
        else if (cmd == "fen")
        {
            std::string fen;
            std::getline(in, fen);
            if (fen.find_first_not_of(' ') == std::string::npos)
                std::cout << game_.position().fen() << '\n';
            else if (auto r = game_.load_fen(fen); !r)
                std::cout << "error: " << r.error() << '\n';
            else
            {
                searcher_.clear();
                show();
            }
        }
        else if (cmd == "undo" || cmd == "u")
        {
            // When playing against the engine take back a full move.
            const bool vs_engine = engine_side_[White] != engine_side_[Black];
            if (!game_.undo())
                std::cout << "nothing to undo\n";
            else if (vs_engine && engine_to_move())
                game_.undo();
            show();
        }
        else if (cmd == "redo")
        {
            if (!game_.redo())
                std::cout << "nothing to redo\n";
            show();
        }
        else if (cmd == "moves")
        {
            Position pos = game_.position();
            for (Move m : game_.legal_moves())
                std::cout << to_san(pos, m) << ' ';
            std::cout << "(" << game_.legal_moves().size() << ")\n";
        }
        else if (cmd == "pgn")
            std::cout << game_.pgn(engine_side_[White] ? "engine" : "human", engine_side_[Black] ? "engine" : "human");
        else if (cmd == "flip")
        {
            options_.flipped = !options_.flipped;
            show();
        }
        else if (cmd == "go")
            engine_move();
        else if (cmd == "play")
        {
            std::string side;
            in >> side;
            engine_side_[White] = side == "white" || side == "both";
            engine_side_[Black] = side == "black" || side == "both";
            if (side != "white" && side != "black" && side != "both" && side != "none")
                std::cout << "usage: play white|black|both|none\n";
            else if (engine_side_[Black] && !engine_side_[White])
                options_.flipped = false;
            else if (engine_side_[White] && !engine_side_[Black])
                options_.flipped = true;
        }
        else if (cmd == "time")
        {
            int ms = 0;
            if (in >> ms && ms > 0)
                movetime_ = Milliseconds{ms};
            std::cout << "engine time per move: " << movetime_.count() << " ms\n";
        }
        else if (cmd == "depth")
        {
            in >> depth_;
            std::cout << (depth_ > 0 ? std::format("engine depth: {}\n", depth_) : "engine uses time limit\n");
        }
        else if (cmd == "analyze" || cmd == "eval")
        {
            int ms = 0;
            in >> ms;
            SearchLimits limits;
            limits.movetime = ms > 0 ? Milliseconds{ms} : movetime_;
            think(limits);
        }
        else if (cmd == "perft" || cmd == "divide")
        {
            int depth = 0;
            if (!(in >> depth) || depth < 1)
            {
                std::cout << "usage: " << cmd << " <depth>\n";
                return;
            }
            Position pos = game_.position();
            const auto t0 = std::chrono::steady_clock::now();
            std::uint64_t nodes = 0;
            if (cmd == "perft")
                nodes = perft_parallel(pos, depth);
            else
            {
                for (const auto& [move, count] : divide(pos, depth))
                {
                    std::cout << std::format("{:6} {}\n", to_uci(move), count);
                    nodes += count;
                }
            }
            const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            std::cout << std::format("nodes {}  time {:.3f}s  {:.1f} Mnps\n", nodes, s,
                                     s > 0 ? static_cast<double>(nodes) / s / 1e6 : 0.0);
        }
        else if (cmd == "d")
            std::cout << game_.position().to_string();
        else
        {
            // Anything else is treated as a move.
            if (auto m = game_.play(trim(line)); !m)
                std::cout << "error: " << m.error() << " (type 'help' for commands)\n";
            else
                show();
        }
    }

    static std::string trim(const std::string& s)
    {
        const auto b = s.find_first_not_of(" \t\r");
        const auto e = s.find_last_not_of(" \t\r");
        return b == std::string::npos ? std::string{} : s.substr(b, e - b + 1);
    }

    [[nodiscard]] bool engine_to_move() const
    {
        return engine_side_[game_.side_to_move()] && !game_.status().is_over();
    }

    [[nodiscard]] std::string prompt() const { return game_.side_to_move() == White ? "white> " : "black> "; }

    // Runs a search, printing every completed iteration.
    SearchResult think(const SearchLimits& limits)
    {
        return searcher_.search(game_.position(), limits, [this](const SearchInfo& info) {
            Position pos = game_.position();
            std::string pv;
            for (Move m : info.pv)
            {
                pv += to_san(pos, m) + ' ';
                pos.make_move(m);
            }
            // Report from white's point of view, which is easier to read for humans.
            const int score = game_.side_to_move() == White ? info.score : -info.score;
            const std::string eval =
                is_mate_score(info.score) ? std::format("#{}", mate_in(score)) : std::format("{:+.2f}", score / 100.0);
            std::cout << std::format("  depth {:2}  eval {:>7}  nodes {:>9}  {:>5} ms  {}\n", info.depth, eval,
                                     info.nodes, info.time.count(), pv);
        });
    }

    void engine_move()
    {
        if (game_.status().is_over())
        {
            std::cout << "the game is over\n";
            return;
        }
        SearchLimits limits;
        if (depth_ > 0)
            limits.depth = depth_;
        else
            limits.movetime = movetime_;

        const SearchResult result = think(limits);
        Position pos = game_.position();
        std::cout << "engine plays " << to_san(pos, result.best) << "\n";
        game_.play(result.best);
        show();
    }

    void show()
    {
        std::cout << '\n' << render_board(game_, options_) << '\n';
        if (const PlayedMove* last = game_.last_move())
            std::cout << "last move: " << last->san << "   ";
        const GameStatus status = game_.status();
        if (status.is_over())
            std::cout << std::format("game over: {} ({})\n", to_string(status.result), to_string(status.reason));
        else
            std::cout << (game_.side_to_move() == White ? "white" : "black") << " to move"
                      << (game_.position().in_check() ? " (check)" : "") << '\n';
    }

    RenderOptions options_;
    Game game_;
    Searcher searcher_;
    bool engine_side_[2] = {false, false};
    Milliseconds movetime_{1000};
    int depth_ = 0;
};

} // namespace

int run_interactive(const RenderOptions& options)
{
    Repl repl(options);
    return repl.run();
}

} // namespace term
