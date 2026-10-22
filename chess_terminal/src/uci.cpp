#include "uci.hpp"

#include <format>
#include <iostream>
#include <mutex>
#include <sstream>
#include <thread>

#include "chess/notation.hpp"
#include "chess/perft.hpp"
#include "chess/position.hpp"

namespace term
{

using namespace chess;

std::string uci_score(int score)
{
    if (is_mate_score(score))
        return std::format("mate {}", mate_in(score));
    return std::format("cp {}", score);
}

namespace
{

class UciSession
{
  public:
    UciSession(std::istream& in, std::ostream& out) : in_(in), out_(out) {}

    int run(std::string_view first_line)
    {
        std::string line(first_line);
        while (!line.empty() || std::getline(in_, line))
        {
            std::istringstream cmd(line);
            line.clear();
            std::string token;
            cmd >> token;

            if (token == "uci")
            {
                send("id name chess 0.1");
                send("id author the chess authors");
                send("option name Hash type spin default 32 min 1 max 4096");
                send("uciok");
            }
            else if (token == "isready")
                send("readyok");
            else if (token == "ucinewgame")
            {
                stop_search();
                searcher_.clear();
                position_ = Position{};
            }
            else if (token == "setoption")
                set_option(cmd);
            else if (token == "position")
                set_position(cmd);
            else if (token == "go")
                go(cmd);
            else if (token == "stop")
                stop_search();
            else if (token == "quit")
                break;
            // Non standard helpers, handy when debugging by hand.
            else if (token == "d")
                send(position_.to_string());
            else if (token == "perft")
            {
                int depth = 1;
                cmd >> depth;
                std::uint64_t total = 0;
                for (const auto& [move, nodes] : divide(position_, depth))
                {
                    send(std::format("{}: {}", to_uci(move), nodes));
                    total += nodes;
                }
                send(std::format("\nNodes searched: {}", total));
            }
        }
        return 0;
    }

  private:
    void send(const std::string& text)
    {
        std::lock_guard lock(out_mutex_);
        out_ << text << std::endl;
    }

    void stop_search()
    {
        searcher_.stop();
        searcher_.wait();
    }

    void set_option(std::istringstream& cmd)
    {
        std::string token, name, value;
        cmd >> token; // "name"
        while (cmd >> token && token != "value")
            name += (name.empty() ? "" : " ") + token;
        cmd >> value;
        if (name == "Hash")
        {
            stop_search();
            searcher_.resize_hash(static_cast<std::size_t>(std::max(1, std::stoi(value))));
        }
    }

    void set_position(std::istringstream& cmd)
    {
        stop_search();
        std::string token;
        cmd >> token;
        if (token == "startpos")
        {
            position_ = Position{};
            cmd >> token; // "moves" (if any)
        }
        else if (token == "fen")
        {
            std::string fen;
            while (cmd >> token && token != "moves")
                fen += token + " ";
            auto pos = Position::from_fen(fen);
            if (!pos)
            {
                send("info string invalid fen: " + pos.error());
                return;
            }
            position_ = std::move(*pos);
        }

        while (cmd >> token)
        {
            auto m = parse_uci(position_, token);
            if (!m)
            {
                send("info string " + m.error());
                return;
            }
            position_.make_move(*m);
        }
    }

    void go(std::istringstream& cmd)
    {
        stop_search();

        SearchLimits limits;
        std::string token;
        while (cmd >> token)
        {
            auto next_int = [&] {
                long long v = 0;
                cmd >> v;
                return v;
            };
            if (token == "depth")
                limits.depth = static_cast<int>(next_int());
            else if (token == "nodes")
                limits.nodes = static_cast<std::uint64_t>(next_int());
            else if (token == "movetime")
                limits.movetime = Milliseconds{next_int()};
            else if (token == "wtime")
                limits.time[White] = Milliseconds{next_int()};
            else if (token == "btime")
                limits.time[Black] = Milliseconds{next_int()};
            else if (token == "winc")
                limits.increment[White] = Milliseconds{next_int()};
            else if (token == "binc")
                limits.increment[Black] = Milliseconds{next_int()};
            else if (token == "movestogo")
                limits.moves_to_go = static_cast<int>(next_int());
            else if (token == "infinite")
                limits.infinite = true;
        }

        searcher_.start(
            position_, limits,
            [this](const SearchInfo& info) {
                std::string pv;
                for (Move m : info.pv)
                    pv += " " + to_uci(m);
                send(std::format("info depth {} seldepth {} score {} nodes {} nps {} time {} pv{}", info.depth,
                                 info.seldepth, uci_score(info.score), info.nodes, info.nps(), info.time.count(), pv));
            },
            [this](const SearchResult& result) {
                std::string best = "bestmove " + to_uci(result.best);
                if (result.ponder)
                    best += " ponder " + to_uci(result.ponder);
                send(best);
            });
    }

    std::istream& in_;
    std::ostream& out_;
    std::mutex out_mutex_;
    Position position_;
    Searcher searcher_; // declared last: its destructor stops / joins the search first
};

} // namespace

int run_uci(std::istream& in, std::ostream& out, std::string_view first_line)
{
    UciSession session(in, out);
    return session.run(first_line);
}

} // namespace term
