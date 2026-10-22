#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <memory>
#include <optional>
#include <thread>
#include <vector>

#include "chess/move.hpp"
#include "chess/position.hpp"

namespace chess
{

using Milliseconds = std::chrono::milliseconds;

inline constexpr int MateScore = 32000;
inline constexpr int InfiniteScore = 32001;

constexpr bool is_mate_score(int score) noexcept
{
    return std::abs(score) >= MateScore - MaxPly;
}

// Mate distance in moves (positive: side to move mates, negative: gets mated).
constexpr int mate_in(int score) noexcept
{
    return score > 0 ? (MateScore - score + 1) / 2 : -(MateScore + score) / 2;
}

struct SearchLimits
{
    int depth = MaxPly - 1;
    std::uint64_t nodes = 0;              // 0 = unlimited
    std::optional<Milliseconds> movetime; // fixed time per move
    // Clock based time control (UCI "go wtime ... btime ...").
    std::optional<Milliseconds> time[2];
    Milliseconds increment[2] = {Milliseconds{0}, Milliseconds{0}};
    int moves_to_go = 0;
    bool infinite = false; // run until stop()
};

struct SearchInfo
{
    int depth = 0;
    int seldepth = 0;
    int score = 0; // centipawns from the side to move's point of view
    std::uint64_t nodes = 0;
    Milliseconds time{0};
    std::vector<Move> pv;

    [[nodiscard]] std::uint64_t nps() const noexcept
    {
        return time.count() > 0 ? nodes * 1000 / static_cast<std::uint64_t>(time.count()) : 0;
    }
};

struct SearchResult
{
    Move best = Move::none();
    Move ponder = Move::none();
    SearchInfo info;
};

// Single threaded alpha-beta searcher: iterative deepening, PVS, transposition
// table, null move pruning, late move reductions, killer / history ordering and
// quiescence search.
//
// Two ways to use it:
//  * search(): blocking, runs on the calling thread.
//  * start():  runs on an internal worker thread; stop() aborts, wait() joins.
//              Callbacks are invoked on the worker thread.
class Searcher
{
  public:
    using InfoCallback = std::function<void(const SearchInfo&)>;
    using DoneCallback = std::function<void(const SearchResult&)>;

    explicit Searcher(std::size_t hash_mb = 32);
    ~Searcher();
    Searcher(const Searcher&) = delete;
    Searcher& operator=(const Searcher&) = delete;

    SearchResult search(const Position& pos, const SearchLimits& limits, const InfoCallback& on_info = {});

    // Starts an asynchronous search (waits for a previous one to finish first).
    void start(const Position& pos, const SearchLimits& limits, InfoCallback on_info = {}, DoneCallback on_done = {});
    // Requests the running search to finish as soon as possible.
    void stop() noexcept { stop_.store(true, std::memory_order_relaxed); }
    // Blocks until an asynchronous search has finished.
    void wait();
    [[nodiscard]] bool running() const noexcept { return running_.load(std::memory_order_acquire); }

    // Forget everything learned (new game).
    void clear();
    void resize_hash(std::size_t mb);

  private:
    struct Impl;
    [[nodiscard]] bool stop_requested() const noexcept { return stop_.load(std::memory_order_relaxed); }
    SearchResult run(const Position& pos, const SearchLimits& limits, const InfoCallback& on_info);

    std::unique_ptr<Impl> impl_;
    std::atomic<bool> stop_{false};
    std::atomic<bool> running_{false};
    std::jthread worker_;
};

} // namespace chess
