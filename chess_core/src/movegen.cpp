#include "chess/movegen.hpp"

namespace chess
{

namespace
{

// Adds one move per bit of `targets`, all starting at `from`.
inline void emit(MoveList& list, Square from, Bitboard targets, Move::Flag flag)
{
    while (targets)
        list.push_back(Move(from, pop_lsb(targets), flag));
}

// Adds one move per bit of `targets`, the origin is target - offset.
inline void emit_shifted(MoveList& list, Bitboard targets, int offset, Move::Flag flag)
{
    while (targets)
    {
        const Square to = pop_lsb(targets);
        list.push_back(Move(to - offset, to, flag));
    }
}

inline void emit_promotions(MoveList& list, Bitboard targets, int offset, bool capture)
{
    while (targets)
    {
        const Square to = pop_lsb(targets);
        const Square from = to - offset;
        list.push_back(Move(from, to, promotion_flag(Queen, capture)));
        list.push_back(Move(from, to, promotion_flag(Knight, capture)));
        list.push_back(Move(from, to, promotion_flag(Rook, capture)));
        list.push_back(Move(from, to, promotion_flag(Bishop, capture)));
    }
}

template <Color Us, GenType G>
class Generator
{
    static constexpr Color Them = ~Us;
    static constexpr Direction Up = Us == White ? North : South;
    static constexpr Direction UpWest = Us == White ? NorthWest : SouthWest;
    static constexpr Direction UpEast = Us == White ? NorthEast : SouthEast;
    static constexpr Bitboard PromotionFrom = Us == White ? Rank7 : Rank2;
    static constexpr Bitboard DoublePushVia = Us == White ? Rank3 : Rank6;

  public:
    Generator(const Position& pos, MoveList& list)
        : pos_(pos), list_(list), ksq_(pos.king_square(Us)), us_(pos.pieces(Us)), them_(pos.pieces(Them)),
          occupied_(us_ | them_)
    {
    }

    void run()
    {
        const Bitboard checkers = pos_.checkers();

        generate_king();
        if (more_than_one(checkers))
            return; // double check: only king moves

        // Squares that resolve a single check (block or capture), or all squares.
        check_mask_ = checkers ? (attacks::between(ksq_, lsb(checkers)) | checkers) : ~Bitboard{0};
        compute_pins();

        generate_pawns();
        generate_pieces();

        if constexpr (G != GenType::Noisy)
            if (!checkers)
                generate_castling();
    }

  private:
    // Is `s` attacked by the opponent given a custom occupancy (king removed etc.)?
    [[nodiscard]] bool attacked(Square s, Bitboard occupied) const
    {
        return (attacks::pawn(Us, s) & pos_.pieces(Them, Pawn)) || (attacks::knight(s) & pos_.pieces(Them, Knight)) ||
               (attacks::king(s) & pos_.pieces(Them, King)) ||
               (attacks::bishop(s, occupied) & pos_.pieces(Them, Bishop, Queen)) ||
               (attacks::rook(s, occupied) & pos_.pieces(Them, Rook, Queen));
    }

    // Destination filter for the requested generation type.
    [[nodiscard]] Bitboard type_mask() const
    {
        if constexpr (G == GenType::All)
            return ~us_;
        else if constexpr (G == GenType::Noisy)
            return them_;
        else
            return ~occupied_;
    }

    void compute_pins()
    {
        // X-ray from the king through our own pieces: every enemy slider hit
        // with exactly one of our pieces in between pins that piece.
        Bitboard snipers = (attacks::rook(ksq_, them_) & pos_.pieces(Them, Rook, Queen)) |
                           (attacks::bishop(ksq_, them_) & pos_.pieces(Them, Bishop, Queen));
        while (snipers)
        {
            const Bitboard blockers = attacks::between(ksq_, pop_lsb(snipers)) & us_;
            if (blockers && !more_than_one(blockers))
                pinned_ |= blockers;
        }
    }

    void generate_king()
    {
        const Bitboard occupied_without_king = occupied_ ^ square_bb(ksq_);
        Bitboard targets = attacks::king(ksq_) & type_mask();
        while (targets)
        {
            const Square to = pop_lsb(targets);
            if (!attacked(to, occupied_without_king))
                list_.push_back(Move(ksq_, to, test(them_, to) ? Move::Capture : Move::Quiet));
        }
    }

    void generate_castling()
    {
        const CastlingRights rights = pos_.castling_rights();
        constexpr CastlingRights OO = Us == White ? WhiteOO : BlackOO;
        constexpr CastlingRights OOO = Us == White ? WhiteOOO : BlackOOO;
        constexpr Square KingSq = relative_square(Us, E1);

        if ((rights & OO) && !(occupied_ & (square_bb(KingSq + 1) | square_bb(KingSq + 2))) &&
            !attacked(KingSq + 1, occupied_) && !attacked(KingSq + 2, occupied_))
        {
            list_.push_back(Move(KingSq, KingSq + 2, Move::KingCastle));
        }
        if ((rights & OOO) && !(occupied_ & (square_bb(KingSq - 1) | square_bb(KingSq - 2) | square_bb(KingSq - 3))) &&
            !attacked(KingSq - 1, occupied_) && !attacked(KingSq - 2, occupied_))
        {
            list_.push_back(Move(KingSq, KingSq - 2, Move::QueenCastle));
        }
    }

    // Set-wise pawn generation for a group of pawns sharing the same destination mask.
    void pawn_moves(Bitboard pawns, Bitboard mask)
    {
        const Bitboard empty = ~occupied_;
        const Bitboard promoting = pawns & PromotionFrom;
        const Bitboard normal = pawns & ~PromotionFrom;

        if constexpr (G != GenType::Noisy)
        {
            const Bitboard push1 = shift<Up>(normal) & empty;
            const Bitboard push2 = shift<Up>(push1 & DoublePushVia) & empty;
            emit_shifted(list_, push1 & mask, Up, Move::Quiet);
            emit_shifted(list_, push2 & mask, 2 * Up, Move::DoublePush);
        }

        if constexpr (G != GenType::Quiet)
        {
            emit_shifted(list_, shift<UpWest>(normal) & them_ & mask, UpWest, Move::Capture);
            emit_shifted(list_, shift<UpEast>(normal) & them_ & mask, UpEast, Move::Capture);

            if (promoting)
            {
                emit_promotions(list_, shift<Up>(promoting) & empty & mask, Up, false);
                emit_promotions(list_, shift<UpWest>(promoting) & them_ & mask, UpWest, true);
                emit_promotions(list_, shift<UpEast>(promoting) & them_ & mask, UpEast, true);
            }
        }
    }

    void generate_pawns()
    {
        const Bitboard pawns = pos_.pieces(Us, Pawn);

        pawn_moves(pawns & ~pinned_, check_mask_);
        // Pinned pawns may only move along the pin ray (one at a time, rare).
        Bitboard pinned_pawns = pawns & pinned_;
        while (pinned_pawns)
        {
            const Square from = pop_lsb(pinned_pawns);
            pawn_moves(square_bb(from), check_mask_ & attacks::line(ksq_, from));
        }

        if constexpr (G != GenType::Quiet)
        {
            const Square ep = pos_.ep_square();
            if (ep == NoSquare)
                return;

            // En passant removes two pieces from a rank, so pins / discovered
            // checks are verified explicitly against the resulting occupancy.
            const Square captured = ep - Up;
            Bitboard candidates = attacks::pawn(Them, ep) & pawns;
            while (candidates)
            {
                const Square from = pop_lsb(candidates);
                const Bitboard occupied = (occupied_ ^ square_bb(from) ^ square_bb(captured)) | square_bb(ep);
                const Bitboard attackers = pos_.attackers_to(ksq_, occupied) & them_ & ~square_bb(captured);
                if (!attackers)
                    list_.push_back(Move(from, ep, Move::EnPassant));
            }
        }
    }

    void generate_pieces()
    {
        const Bitboard mask = type_mask() & check_mask_;

        // Pinned knights can never move.
        Bitboard knights = pos_.pieces(Us, Knight) & ~pinned_;
        while (knights)
        {
            const Square from = pop_lsb(knights);
            add_targets(from, attacks::knight(from) & mask);
        }

        Bitboard diagonal = pos_.pieces(Us, Bishop, Queen);
        while (diagonal)
        {
            const Square from = pop_lsb(diagonal);
            Bitboard targets = attacks::bishop(from, occupied_) & mask;
            if (test(pinned_, from))
                targets &= attacks::line(ksq_, from);
            add_targets(from, targets);
        }

        Bitboard straight = pos_.pieces(Us, Rook, Queen);
        while (straight)
        {
            const Square from = pop_lsb(straight);
            Bitboard targets = attacks::rook(from, occupied_) & mask;
            if (test(pinned_, from))
                targets &= attacks::line(ksq_, from);
            add_targets(from, targets);
        }
    }

    void add_targets(Square from, Bitboard targets)
    {
        if constexpr (G != GenType::Quiet)
            emit(list_, from, targets & them_, Move::Capture);
        if constexpr (G != GenType::Noisy)
            emit(list_, from, targets & ~them_, Move::Quiet);
    }

    const Position& pos_;
    MoveList& list_;
    const Square ksq_;
    const Bitboard us_;
    const Bitboard them_;
    const Bitboard occupied_;
    Bitboard check_mask_ = 0;
    Bitboard pinned_ = 0;
};

} // namespace

template <GenType G>
void generate(const Position& pos, MoveList& list)
{
    if (pos.side_to_move() == White)
        Generator<White, G>(pos, list).run();
    else
        Generator<Black, G>(pos, list).run();
}

template void generate<GenType::All>(const Position&, MoveList&);
template void generate<GenType::Noisy>(const Position&, MoveList&);
template void generate<GenType::Quiet>(const Position&, MoveList&);

} // namespace chess
