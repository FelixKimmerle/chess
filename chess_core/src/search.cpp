#include "chess/search.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <thread>

#include "chess/eval.hpp"
#include "chess/movegen.hpp"

namespace chess
{

namespace
{

using Clock = std::chrono::steady_clock;

// ---------------------------------------------------------------------------
// Transposition table
// ---------------------------------------------------------------------------

enum Bound : std::uint8_t
{
    BoundNone,
    BoundUpper, // fail low: score <= alpha
    BoundLower, // fail high: score >= beta
    BoundExact,
};

struct TTEntry
{
    Key key = 0;
    Move move = Move::none();
    std::int16_t score = 0;
    std::uint8_t depth = 0;
    Bound bound = BoundNone;
};

class TranspositionTable
{
  public:
    explicit TranspositionTable(std::size_t mb) { resize(mb); }

    void resize(std::size_t mb)
    {
        const std::size_t entries = std::max<std::size_t>(1, mb * 1024 * 1024 / sizeof(TTEntry));
        table_.assign(std::bit_floor(entries), TTEntry{});
        mask_ = table_.size() - 1;
    }

    void clear() { std::fill(table_.begin(), table_.end(), TTEntry{}); }

    [[nodiscard]] const TTEntry* probe(Key key) const
    {
        const TTEntry& e = table_[key & mask_];
        return e.key == key && e.bound != BoundNone ? &e : nullptr;
    }

    void store(Key key, Move move, int score, int depth, Bound bound)
    {
        TTEntry& e = table_[key & mask_];
        // Prefer deeper / exact entries of the same position, always replace others.
        if (e.key == key && bound != BoundExact && depth + 2 < e.depth)
            return;
        if (e.key != key || move)
            e.move = move;
        e.key = key;
        e.score = static_cast<std::int16_t>(score);
        e.depth = static_cast<std::uint8_t>(std::clamp(depth, 0, 255));
        e.bound = bound;
    }

  private:
    std::vector<TTEntry> table_;
    std::size_t mask_ = 0;
};

// Mate scores are stored relative to the node, not to the root.
int score_to_tt(int score, int ply)
{
    if (score >= MateScore - MaxPly)
        return score + ply;
    if (score <= -MateScore + MaxPly)
        return score - ply;
    return score;
}

int score_from_tt(int score, int ply)
{
    if (score >= MateScore - MaxPly)
        return score - ply;
    if (score <= -MateScore + MaxPly)
        return score + ply;
    return score;
}

// Late move reduction table, indexed by [depth][move number].
const auto Reductions = [] {
    std::array<std::array<int, 64>, MaxPly> r{};
    for (int d = 1; d < MaxPly; ++d)
        for (int m = 1; m < 64; ++m)
            r[d][m] = static_cast<int>(0.75 + std::log(d) * std::log(m) / 2.25);
    return r;
}();

} // namespace

// ---------------------------------------------------------------------------
// Search implementation
// ---------------------------------------------------------------------------

struct Searcher::Impl
{
    explicit Impl(std::size_t hash_mb) : tt(hash_mb) {}

    TranspositionTable tt;
    std::array<std::array<Move, 2>, MaxPly> killers{};
    std::array<std::array<std::array<int, 64>, 64>, 2> history{};
    std::array<std::array<Move, MaxPly>, MaxPly> pv{};
    std::array<int, MaxPly> pv_length{};

    std::uint64_t nodes = 0;
    int seldepth = 0;
    Clock::time_point start;
    std::optional<Milliseconds> hard_limit;
    std::optional<Milliseconds> soft_limit;
    std::uint64_t node_limit = 0;
    const std::atomic<bool>* stop_flag = nullptr;
    bool aborted = false;

    [[nodiscard]] Milliseconds elapsed() const
    {
        return std::chrono::duration_cast<Milliseconds>(Clock::now() - start);
    }

    void clear_history()
    {
        for (auto& k : killers)
            k.fill(Move::none());
        for (auto& side : history)
            for (auto& from : side)
                from.fill(0);
    }

    void check_abort()
    {
        if ((nodes & 2047) != 0)
            return;
        if (stop_flag->load(std::memory_order_relaxed) || (hard_limit && elapsed() >= *hard_limit) ||
            (node_limit && nodes >= node_limit))
            aborted = true;
    }

    // --- move ordering ---------------------------------------------------

    static constexpr int TTMoveScore = 1'000'000;
    static constexpr int CaptureScore = 100'000;
    static constexpr int KillerScore = 90'000;

    void score_moves(const Position& pos, const MoveList& moves, std::array<int, MaxMoves>& scores, Move tt_move,
                     int ply) const
    {
        const Color us = pos.side_to_move();
        for (std::size_t i = 0; i < moves.size(); ++i)
        {
            const Move m = moves[i];
            int& s = scores[i];
            if (m == tt_move)
                s = TTMoveScore;
            else if (m.is_capture() || m.is_promotion())
            {
                // MVV-LVA: most valuable victim first, then least valuable attacker.
                const PieceType victim = pos.captured_type(m);
                const PieceType attacker = type_of(pos.piece_on(m.from()));
                s = CaptureScore + (victim != NoPieceType ? PieceValue[victim] * 10 : 0) - PieceValue[attacker] / 10;
                if (m.is_promotion())
                    s += m.promotion_type() == Queen ? PieceValue[Queen] * 10 : -CaptureScore / 2;
            }
            else if (ply < MaxPly && m == killers[ply][0])
                s = KillerScore;
            else if (ply < MaxPly && m == killers[ply][1])
                s = KillerScore - 1;
            else
                s = history[us][m.from()][m.to()];
        }
    }

    // Selection sort step: moves the best remaining move to index i.
    static Move pick(MoveList& moves, std::array<int, MaxMoves>& scores, std::size_t i)
    {
        std::size_t best = i;
        for (std::size_t j = i + 1; j < moves.size(); ++j)
            if (scores[j] > scores[best])
                best = j;
        std::swap(moves[i], moves[best]);
        std::swap(scores[i], scores[best]);
        return moves[i];
    }

    void update_quiet_stats(const Position& pos, Move m, int depth, int ply)
    {
        if (killers[ply][0] != m)
        {
            killers[ply][1] = killers[ply][0];
            killers[ply][0] = m;
        }
        int& h = history[pos.side_to_move()][m.from()][m.to()];
        h += depth * depth;
        if (h > KillerScore / 2)
        {
            // Age the whole table to keep history below killer scores.
            for (auto& side : history)
                for (auto& from : side)
                    for (int& v : from)
                        v /= 2;
        }
    }

    // --- quiescence ------------------------------------------------------

    int qsearch(Position& pos, int alpha, int beta, int ply)
    {
        ++nodes;
        check_abort();
        if (aborted)
            return 0;
        seldepth = std::max(seldepth, ply);
        if (ply >= MaxPly - 1)
            return evaluate(pos);

        const bool in_check = pos.in_check();
        int best = -InfiniteScore;
        int stand_pat = 0;
        if (!in_check)
        {
            stand_pat = evaluate(pos);
            if (stand_pat >= beta)
                return stand_pat;
            alpha = std::max(alpha, stand_pat);
            best = stand_pat;
        }

        MoveList moves;
        if (in_check)
            generate<GenType::All>(pos, moves);
        else
            generate<GenType::Noisy>(pos, moves);
        if (in_check && moves.empty())
            return -MateScore + ply;

        std::array<int, MaxMoves> scores;
        score_moves(pos, moves, scores, Move::none(), MaxPly);

        for (std::size_t i = 0; i < moves.size(); ++i)
        {
            const Move m = pick(moves, scores, i);
            if (!in_check)
            {
                if (m.is_promotion() && m.promotion_type() != Queen)
                    continue;
                // Delta pruning: even winning the piece cannot raise alpha.
                const PieceType victim = pos.captured_type(m);
                if (!m.is_promotion() && victim != NoPieceType && stand_pat + PieceValue[victim] + 200 < alpha)
                    continue;
            }

            pos.make_move(m);
            const int score = -qsearch(pos, -beta, -alpha, ply + 1);
            pos.unmake_move(m);
            if (aborted)
                return 0;

            if (score > best)
            {
                best = score;
                if (score > alpha)
                {
                    alpha = score;
                    if (alpha >= beta)
                        break;
                }
            }
        }
        return best;
    }

    // --- main search -----------------------------------------------------

    int search(Position& pos, int alpha, int beta, int depth, int ply, bool allow_null)
    {
        pv_length[ply] = ply;
        const bool root = ply == 0;
        const bool pv_node = beta - alpha > 1;

        if (!root)
        {
            if (pos.is_repetition(1) || pos.is_fifty_move_draw() || pos.is_insufficient_material())
                return 0;
            // Mate distance pruning
            alpha = std::max(alpha, -MateScore + ply);
            beta = std::min(beta, MateScore - ply - 1);
            if (alpha >= beta)
                return alpha;
        }
        if (ply >= MaxPly - 1)
            return evaluate(pos);

        const bool in_check = pos.in_check();
        if (in_check)
            ++depth; // check extension
        if (depth <= 0)
            return qsearch(pos, alpha, beta, ply);

        ++nodes;
        check_abort();
        if (aborted)
            return 0;
        seldepth = std::max(seldepth, ply);

        // Transposition table
        Move tt_move = Move::none();
        if (const TTEntry* e = tt.probe(pos.hash()))
        {
            tt_move = e->move;
            if (!pv_node && e->depth >= depth)
            {
                const int s = score_from_tt(e->score, ply);
                if (e->bound == BoundExact || (e->bound == BoundLower && s >= beta) ||
                    (e->bound == BoundUpper && s <= alpha))
                    return s;
            }
        }

        const Color us = pos.side_to_move();
        const int static_eval = in_check ? -InfiniteScore : evaluate(pos);
        const bool has_pieces = (pos.pieces(us) & ~pos.pieces(Pawn) & ~pos.pieces(King)) != 0;

        if (!pv_node && !in_check)
        {
            // Reverse futility pruning
            if (depth <= 6 && static_eval - 80 * depth >= beta && !is_mate_score(beta))
                return static_eval;

            // Null move pruning (not in pawn endings because of zugzwang)
            if (allow_null && depth >= 3 && static_eval >= beta && has_pieces)
            {
                const int r = 3 + depth / 6;
                pos.make_null_move();
                const int score = -search(pos, -beta, -beta + 1, depth - 1 - r, ply + 1, false);
                pos.unmake_null_move();
                if (aborted)
                    return 0;
                if (score >= beta)
                    return is_mate_score(score) ? beta : score;
            }
        }

        MoveList moves;
        generate(pos, moves);
        if (moves.empty())
            return in_check ? -MateScore + ply : 0;

        std::array<int, MaxMoves> scores;
        score_moves(pos, moves, scores, tt_move, ply);

        const int original_alpha = alpha;
        int best_score = -InfiniteScore;
        Move best_move = Move::none();

        for (std::size_t i = 0; i < moves.size(); ++i)
        {
            const Move m = pick(moves, scores, i);
            const bool quiet = m.is_quiet();

            pos.make_move(m);
            const bool gives_check = pos.in_check();

            int score;
            if (i == 0)
            {
                score = -search(pos, -beta, -alpha, depth - 1, ply + 1, true);
            }
            else
            {
                // Late move reductions for quiet moves ordered late.
                int r = 0;
                if (depth >= 3 && i >= 3 && quiet && !in_check && !gives_check)
                {
                    r = Reductions[static_cast<std::size_t>(std::min(depth, MaxPly - 1))][std::min<std::size_t>(i, 63)];
                    if (pv_node)
                        --r;
                    r = std::clamp(r, 0, depth - 2);
                }
                // Principal variation search: null window first.
                score = -search(pos, -alpha - 1, -alpha, depth - 1 - r, ply + 1, true);
                if (score > alpha && r > 0)
                    score = -search(pos, -alpha - 1, -alpha, depth - 1, ply + 1, true);
                if (score > alpha && score < beta)
                    score = -search(pos, -beta, -alpha, depth - 1, ply + 1, true);
            }
            pos.unmake_move(m);
            if (aborted)
                return 0;

            if (score > best_score)
            {
                best_score = score;
                best_move = m;
                if (score > alpha)
                {
                    alpha = score;
                    pv[ply][ply] = m;
                    for (int j = ply + 1; j < pv_length[ply + 1]; ++j)
                        pv[ply][j] = pv[ply + 1][j];
                    pv_length[ply] = std::max(pv_length[ply + 1], ply + 1);

                    if (alpha >= beta)
                    {
                        if (quiet)
                            update_quiet_stats(pos, m, depth, ply);
                        break;
                    }
                }
            }
        }

        const Bound bound = best_score >= beta ? BoundLower : best_score > original_alpha ? BoundExact : BoundUpper;
        tt.store(pos.hash(), best_move, score_to_tt(best_score, ply), depth, bound);
        return best_score;
    }

    void setup_time(const Position& pos, const SearchLimits& limits)
    {
        hard_limit.reset();
        soft_limit.reset();
        node_limit = limits.nodes;
        if (limits.infinite)
            return;

        if (limits.movetime)
        {
            hard_limit = soft_limit = *limits.movetime;
            return;
        }

        const Color us = pos.side_to_move();
        if (limits.time[us])
        {
            using namespace std::chrono_literals;
            const Milliseconds remaining = *limits.time[us];
            const Milliseconds overhead = 30ms;
            const int moves_to_go = limits.moves_to_go > 0 ? limits.moves_to_go : 30;
            const Milliseconds base = remaining / moves_to_go + limits.increment[us] * 3 / 4;
            const Milliseconds max_time = std::max(Milliseconds{1}, remaining - overhead);
            soft_limit = std::clamp(base, Milliseconds{1}, max_time);
            hard_limit = std::clamp(base * 3, Milliseconds{1}, std::max(Milliseconds{1}, max_time / 2));
            hard_limit = std::max(*hard_limit, *soft_limit);
        }
    }
};

Searcher::Searcher(std::size_t hash_mb) : impl_(std::make_unique<Impl>(hash_mb))
{
}

Searcher::~Searcher()
{
    stop();
    wait();
}

void Searcher::wait()
{
    if (worker_.joinable())
        worker_.join();
}

void Searcher::start(const Position& pos, const SearchLimits& limits, InfoCallback on_info, DoneCallback on_done)
{
    stop();
    wait();
    // Reset synchronously so a stop() issued right after start() is never lost.
    stop_.store(false, std::memory_order_relaxed);
    running_.store(true, std::memory_order_release);
    worker_ = std::jthread([this, pos, limits, on_info = std::move(on_info), on_done = std::move(on_done)] {
        const SearchResult result = run(pos, limits, on_info);
        running_.store(false, std::memory_order_release);
        if (on_done)
            on_done(result);
    });
}

void Searcher::clear()
{
    impl_->tt.clear();
    impl_->clear_history();
}

void Searcher::resize_hash(std::size_t mb)
{
    impl_->tt.resize(mb);
}

SearchResult Searcher::search(const Position& pos, const SearchLimits& limits, const InfoCallback& on_info)
{
    wait();
    stop_.store(false, std::memory_order_relaxed);
    return run(pos, limits, on_info);
}

SearchResult Searcher::run(const Position& root, const SearchLimits& limits, const InfoCallback& on_info)
{
    Impl& s = *impl_;
    s.stop_flag = &stop_;
    s.aborted = false;
    s.nodes = 0;
    s.start = Clock::now();
    s.setup_time(root, limits);
    for (auto& k : s.killers)
        k.fill(Move::none());

    Position pos = root;
    SearchResult result;

    const MoveList root_moves = legal_moves(pos);
    if (root_moves.empty())
        return result;
    result.best = root_moves[0]; // fallback if not even depth 1 completes

    int previous_score = 0;
    const int max_depth = std::clamp(limits.depth, 1, MaxPly - 1);
    for (int depth = 1; depth <= max_depth; ++depth)
    {
        s.seldepth = 0;

        // Aspiration window around the previous score.
        int delta = 30;
        int alpha = -InfiniteScore;
        int beta = InfiniteScore;
        if (depth >= 5)
        {
            alpha = std::max(previous_score - delta, -InfiniteScore);
            beta = std::min(previous_score + delta, InfiniteScore);
        }

        int score = 0;
        while (true)
        {
            score = s.search(pos, alpha, beta, depth, 0, false);
            if (s.aborted)
                break;
            if (score <= alpha)
                alpha = std::max(score - delta, -InfiniteScore);
            else if (score >= beta)
                beta = std::min(score + delta, InfiniteScore);
            else
                break;
            delta *= 2;
        }
        if (s.aborted)
            break;

        previous_score = score;
        result.best = s.pv[0][0];
        result.ponder = s.pv_length[0] > 1 ? s.pv[0][1] : Move::none();
        result.info.depth = depth;
        result.info.seldepth = s.seldepth;
        result.info.score = score;
        result.info.nodes = s.nodes;
        result.info.time = s.elapsed();
        result.info.pv.assign(s.pv[0].begin(), s.pv[0].begin() + s.pv_length[0]);
        if (on_info)
            on_info(result.info);

        // Stop early when a mate was found or the next iteration would likely overrun.
        if (!limits.infinite && is_mate_score(score) && depth > 2 * std::abs(mate_in(score)) + 2)
            break;
        if (s.soft_limit && s.elapsed() * 2 >= *s.soft_limit && !limits.movetime)
            break;
    }

    // In infinite mode the caller expects us to keep "thinking" until stop().
    while (limits.infinite && !stop_requested() && !s.aborted)
        std::this_thread::sleep_for(Milliseconds{5});

    result.info.nodes = s.nodes;
    result.info.time = s.elapsed();
    return result;
}

} // namespace chess
