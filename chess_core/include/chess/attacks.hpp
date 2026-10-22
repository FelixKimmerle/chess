#pragma once

#include <array>

#include "chess/bitboard.hpp"

#if defined(CHESS_USE_PEXT)
#include <immintrin.h>
#endif

// Attack lookup tables. Leapers (pawn / knight / king) are computed at compile
// time, sliders use "fancy" magic bitboards (or BMI2 PEXT when CHESS_USE_PEXT is
// defined) that are initialised once at runtime by attacks::init().
namespace chess::attacks
{

// Initialises the slider tables. Idempotent and thread safe; Position calls it,
// so users normally never have to.
void init();

namespace detail
{

constexpr Bitboard leaper_attacks(Square s, std::initializer_list<std::pair<int, int>> deltas)
{
    Bitboard result = 0;
    for (auto [df, dr] : deltas)
    {
        const int f = file_of(s) + df;
        const int r = rank_of(s) + dr;
        if (f >= 0 && f < 8 && r >= 0 && r < 8)
            result |= square_bb(make_square(f, r));
    }
    return result;
}

constexpr auto make_knight_table()
{
    std::array<Bitboard, 64> t{};
    for (int s = 0; s < 64; ++s)
        t[s] = leaper_attacks(static_cast<Square>(s),
                              {{1, 2}, {2, 1}, {2, -1}, {1, -2}, {-1, -2}, {-2, -1}, {-2, 1}, {-1, 2}});
    return t;
}

constexpr auto make_king_table()
{
    std::array<Bitboard, 64> t{};
    for (int s = 0; s < 64; ++s)
        t[s] = leaper_attacks(static_cast<Square>(s),
                              {{1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}, {0, -1}, {1, -1}});
    return t;
}

constexpr auto make_pawn_table()
{
    std::array<std::array<Bitboard, 64>, 2> t{};
    for (int s = 0; s < 64; ++s)
    {
        t[White][s] = leaper_attacks(static_cast<Square>(s), {{-1, 1}, {1, 1}});
        t[Black][s] = leaper_attacks(static_cast<Square>(s), {{-1, -1}, {1, -1}});
    }
    return t;
}

inline constexpr std::array<Bitboard, 64> KnightTable = make_knight_table();
inline constexpr std::array<Bitboard, 64> KingTable = make_king_table();
inline constexpr std::array<std::array<Bitboard, 64>, 2> PawnTable = make_pawn_table();

struct Magic
{
    Bitboard mask = 0;
    Bitboard magic = 0;
    Bitboard* attacks = nullptr;
    unsigned shift = 0;

    [[nodiscard]] unsigned index(Bitboard occupied) const noexcept
    {
#if defined(CHESS_USE_PEXT)
        return static_cast<unsigned>(_pext_u64(occupied, mask));
#else
        return static_cast<unsigned>(((occupied & mask) * magic) >> shift);
#endif
    }

    [[nodiscard]] Bitboard operator()(Bitboard occupied) const noexcept { return attacks[index(occupied)]; }
};

extern std::array<Magic, 64> RookMagics;
extern std::array<Magic, 64> BishopMagics;
extern std::array<std::array<Bitboard, 64>, 64> BetweenTable;
extern std::array<std::array<Bitboard, 64>, 64> LineTable;

} // namespace detail

inline Bitboard pawn(Color c, Square s) noexcept
{
    return detail::PawnTable[c][s];
}

inline Bitboard knight(Square s) noexcept
{
    return detail::KnightTable[s];
}

inline Bitboard king(Square s) noexcept
{
    return detail::KingTable[s];
}

inline Bitboard bishop(Square s, Bitboard occupied) noexcept
{
    return detail::BishopMagics[s](occupied);
}

inline Bitboard rook(Square s, Bitboard occupied) noexcept
{
    return detail::RookMagics[s](occupied);
}

inline Bitboard queen(Square s, Bitboard occupied) noexcept
{
    return bishop(s, occupied) | rook(s, occupied);
}

// Attacks of a non pawn piece type.
inline Bitboard piece(PieceType pt, Square s, Bitboard occupied) noexcept
{
    switch (pt)
    {
    case Knight: return knight(s);
    case Bishop: return bishop(s, occupied);
    case Rook: return rook(s, occupied);
    case Queen: return queen(s, occupied);
    case King: return king(s);
    default: return 0;
    }
}

// Squares strictly between a and b if they share a rank, file or diagonal, else 0.
inline Bitboard between(Square a, Square b) noexcept
{
    return detail::BetweenTable[a][b];
}

// The full board-edge to board-edge line through a and b (including both), else 0.
inline Bitboard line(Square a, Square b) noexcept
{
    return detail::LineTable[a][b];
}

inline bool aligned(Square a, Square b, Square c) noexcept
{
    return test(line(a, b), c);
}

} // namespace chess::attacks
