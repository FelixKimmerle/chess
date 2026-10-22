#include "engine_controller.hpp"

namespace ui
{

void EngineController::start(const chess::Position& pos, const chess::SearchLimits& limits, std::uint64_t generation)
{
    searcher_.stop();
    searcher_.wait();
    {
        std::lock_guard lock(mutex_);
        info_.reset();
        result_.reset();
        generation_ = generation;
    }
    searcher_.start(
        pos, limits,
        [this](const chess::SearchInfo& info) {
            std::lock_guard lock(mutex_);
            info_ = info;
        },
        [this, generation](const chess::SearchResult& result) {
            std::lock_guard lock(mutex_);
            result_ = Result{generation, result};
        });
}

void EngineController::stop()
{
    searcher_.stop();
    searcher_.wait();
}

void EngineController::clear()
{
    stop();
    searcher_.clear();
    std::lock_guard lock(mutex_);
    info_.reset();
    result_.reset();
}

std::optional<chess::SearchInfo> EngineController::info() const
{
    std::lock_guard lock(mutex_);
    return info_;
}

std::optional<EngineController::Result> EngineController::take_result()
{
    std::lock_guard lock(mutex_);
    auto r = std::move(result_);
    result_.reset();
    return r;
}

} // namespace ui
