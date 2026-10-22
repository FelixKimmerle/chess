#pragma once

#include <bit>
#include <cassert>
#include <string>

#include "chess/types.hpp"

namespace chess
{

constexpr Bitboard FileA = 0x0101010101010101ULL;
constexpr Bitboard FileB = FileA << 1;
constexpr Bitboard FileC = FileA << 2;
constexpr Bitboard FileD = FileA << 3;
constexpr Bitboard FileE = FileA << 4;
constexpr Bitboard FileF = FileA << 5;
constexpr Bitboard FileG = FileA << 6;
constexpr Bitboard FileH = FileA << 7;

constexpr Bitboard Rank1 = 0xFFULL;
constexpr Bitboard Rank2 = Rank1 << (8 * 1);
constexpr Bitboard Rank3 = Rank1 << (8 * 2);
constexpr Bitboard Rank4 = Rank1 << (8 * 3);
constexpr Bitboard Rank5 = Rank1 << (8 * 4);
constexpr Bitboard Rank6 = Rank1 << (8 * 5);
constexpr Bitboard Rank7 = Rank1 << (8 * 6);
constexpr Bitboard Rank8 = Rank1 << (8 * 7);

constexpr Bitboard LightSquares = 0x55AA55AA55AA55AAULL;
constexpr Bitboard DarkSquares = ~LightSquares;

constexpr Bitboard file_bb(int file) noexcept
{
    return FileA << file;
}

constexpr Bitboard rank_bb(int rank) noexcept
{
    return Rank1 << (8 * rank);
}

constexpr Bitboard square_bb(Square s) noexcept
{
    assert(is_ok(s));
    return Bitboard{1} << s;
}

constexpr bool test(Bitboard b, Square s) noexcept
{
    return (b & square_bb(s)) != 0;
}

constexpr int popcount(Bitboard b) noexcept
{
    return std::popcount(b);
}

constexpr bool more_than_one(Bitboard b) noexcept
{
    return (b & (b - 1)) != 0;
}

constexpr Square lsb(Bitboard b) noexcept
{
    assert(b != 0);
    return static_cast<Square>(std::countr_zero(b));
}

constexpr Square msb(Bitboard b) noexcept
{
    assert(b != 0);
    return static_cast<Square>(63 - std::countl_zero(b));
}

// Returns and clears the least significant bit.
constexpr Square pop_lsb(Bitboard& b) noexcept
{
    const Square s = lsb(b);
    b &= b - 1;
    return s;
}

enum Direction : int
{
    North = 8,
    South = -8,
    East = 1,
    West = -1,
    NorthEast = North + East,
    NorthWest = North + West,
    SouthEast = South + East,
    SouthWest = South + West,
};

// Shift a whole bitboard one step in a direction, discarding wrap-arounds.
template <Direction D>
constexpr Bitboard shift(Bitboard b) noexcept
{
    if constexpr (D == North)
        return b << 8;
    else if constexpr (D == South)
        return b >> 8;
    else if constexpr (D == East)
        return (b & ~FileH) << 1;
    else if constexpr (D == West)
        return (b & ~FileA) >> 1;
    else if constexpr (D == NorthEast)
        return (b & ~FileH) << 9;
    else if constexpr (D == NorthWest)
        return (b & ~FileA) << 7;
    else if constexpr (D == SouthEast)
        return (b & ~FileH) >> 7;
    else if constexpr (D == SouthWest)
        return (b & ~FileA) >> 9;
}

template <Color C>
constexpr Bitboard pawn_attacks_bb(Bitboard pawns) noexcept
{
    if constexpr (C == White)
        return shift<NorthWest>(pawns) | shift<NorthEast>(pawns);
    else
        return shift<SouthWest>(pawns) | shift<SouthEast>(pawns);
}

// 8x8 ascii diagram of a bitboard, rank 8 on top (debugging helper).
std::string to_string(Bitboard b);

} // namespace chess
