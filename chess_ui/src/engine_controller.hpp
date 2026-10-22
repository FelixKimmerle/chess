#pragma once

#include <cstdint>
#include <mutex>
#include <optional>

#include "chess/position.hpp"
#include "chess/search.hpp"

namespace ui
{

// Bridges the asynchronous Searcher to the UI thread. Search callbacks run on
// the engine thread and only write into a mutex protected mailbox that the UI
// polls once per frame. Every request carries a `generation` so results for a
// position that is no longer on the board can be discarded.
class EngineController
{
  public:
    struct Result
    {
        std::uint64_t generation = 0;
        chess::SearchResult search;
    };

    void start(const chess::Position& pos, const chess::SearchLimits& limits, std::uint64_t generation);
    void stop();
    void clear();

    [[nodiscard]] bool busy() const noexcept { return searcher_.running(); }
    [[nodiscard]] std::uint64_t generation() const noexcept { return generation_; }

    // Latest iteration of the running / last search (empty until depth 1 finished).
    [[nodiscard]] std::optional<chess::SearchInfo> info() const;
    // Final result of a finished search; returned once.
    [[nodiscard]] std::optional<Result> take_result();

  private:
    mutable std::mutex mutex_;
    std::optional<chess::SearchInfo> info_;
    std::optional<Result> result_;
    std::uint64_t generation_ = 0;
    chess::Searcher searcher_{64}; // last member: joins the worker before the mailbox dies
};

} // namespace ui
