#pragma once

#include <cstdint>

namespace chess
{

using Bitboard = std::uint64_t;
using Key = std::uint64_t;

enum Color : std::uint8_t
{
    White,
    Black,
};

constexpr Color operator~(Color c) noexcept
{
    return static_cast<Color>(c ^ 1);
}

enum PieceType : std::uint8_t
{
    Pawn,
    Knight,
    Bishop,
    Rook,
    Queen,
    King,
    NoPieceType,
};

// Piece = PieceType + 6 * Color, NoPiece marks an empty square.
enum Piece : std::uint8_t
{
    WhitePawn,
    WhiteKnight,
    WhiteBishop,
    WhiteRook,
    WhiteQueen,
    WhiteKing,
    BlackPawn,
    BlackKnight,
    BlackBishop,
    BlackRook,
    BlackQueen,
    BlackKing,
    NoPiece,
};

constexpr Piece make_piece(Color c, PieceType pt) noexcept
{
    return static_cast<Piece>(pt + 6 * c);
}

constexpr PieceType type_of(Piece p) noexcept
{
    return p == NoPiece ? NoPieceType : static_cast<PieceType>(p % 6);
}

constexpr Color color_of(Piece p) noexcept
{
    return static_cast<Color>(p / 6);
}

// Little-endian rank-file mapping: a1 = 0, h1 = 7, a8 = 56, h8 = 63.
// clang-format off
enum Square : std::uint8_t
{
    A1, B1, C1, D1, E1, F1, G1, H1,
    A2, B2, C2, D2, E2, F2, G2, H2,
    A3, B3, C3, D3, E3, F3, G3, H3,
    A4, B4, C4, D4, E4, F4, G4, H4,
    A5, B5, C5, D5, E5, F5, G5, H5,
    A6, B6, C6, D6, E6, F6, G6, H6,
    A7, B7, C7, D7, E7, F7, G7, H7,
    A8, B8, C8, D8, E8, F8, G8, H8,
    NoSquare,
};
// clang-format on

constexpr int SquareCount = 64;

constexpr Square make_square(int file, int rank) noexcept
{
    return static_cast<Square>(rank * 8 + file);
}

constexpr int file_of(Square s) noexcept
{
    return s & 7;
}

constexpr int rank_of(Square s) noexcept
{
    return s >> 3;
}

constexpr bool is_ok(Square s) noexcept
{
    return s < NoSquare;
}

// Mirror vertically (a1 <-> a8), used to view the board from black's side.
constexpr Square flip_rank(Square s) noexcept
{
    return static_cast<Square>(s ^ 56);
}

constexpr Square relative_square(Color c, Square s) noexcept
{
    return c == White ? s : flip_rank(s);
}

constexpr int relative_rank(Color c, int rank) noexcept
{
    return c == White ? rank : 7 - rank;
}

// Square offset in "forward" direction for the given side.
constexpr int pawn_push(Color c) noexcept
{
    return c == White ? 8 : -8;
}

constexpr Square operator+(Square s, int d) noexcept
{
    return static_cast<Square>(static_cast<int>(s) + d);
}

constexpr Square operator-(Square s, int d) noexcept
{
    return static_cast<Square>(static_cast<int>(s) - d);
}

enum CastlingRights : std::uint8_t
{
    NoCastling = 0,
    WhiteOO = 1 << 0,
    WhiteOOO = 1 << 1,
    BlackOO = 1 << 2,
    BlackOOO = 1 << 3,
    WhiteCastling = WhiteOO | WhiteOOO,
    BlackCastling = BlackOO | BlackOOO,
    AllCastling = WhiteCastling | BlackCastling,
};

constexpr CastlingRights operator|(CastlingRights a, CastlingRights b) noexcept
{
    return static_cast<CastlingRights>(static_cast<unsigned>(a) | b);
}

constexpr CastlingRights operator&(CastlingRights a, CastlingRights b) noexcept
{
    return static_cast<CastlingRights>(static_cast<unsigned>(a) & b);
}

constexpr CastlingRights operator~(CastlingRights a) noexcept
{
    return static_cast<CastlingRights>(~static_cast<unsigned>(a) & AllCastling);
}

constexpr CastlingRights& operator&=(CastlingRights& a, CastlingRights b) noexcept
{
    return a = a & b;
}

constexpr CastlingRights& operator|=(CastlingRights& a, CastlingRights b) noexcept
{
    return a = a | b;
}

constexpr int MaxMoves = 256; // upper bound of legal moves in any position (max known is 218)
constexpr int MaxPly = 128;   // maximum search depth

} // namespace chess
