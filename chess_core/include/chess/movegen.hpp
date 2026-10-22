#pragma once

#include "chess/move.hpp"
#include "chess/position.hpp"

namespace chess
{

enum class GenType
{
    All,   // every legal move
    Noisy, // captures (incl. en passant) and promotions - used by quiescence search
    Quiet, // everything else (incl. castling)
};

// Generates strictly legal moves (no pseudo-legal filtering needed afterwards).
// Pins and checks are resolved during generation, which makes leaf counting in
// perft as cheap as list.size().
template <GenType G = GenType::All>
void generate(const Position& pos, MoveList& list);

extern template void generate<GenType::All>(const Position&, MoveList&);
extern template void generate<GenType::Noisy>(const Position&, MoveList&);
extern template void generate<GenType::Quiet>(const Position&, MoveList&);

inline MoveList legal_moves(const Position& pos)
{
    MoveList list;
    generate<GenType::All>(pos, list);
    return list;
}

inline bool is_legal(const Position& pos, Move m)
{
    return legal_moves(pos).contains(m);
}

} // namespace chess
