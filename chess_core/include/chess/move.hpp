#pragma once

#include <array>
#include <cstddef>
#include <string>

#include "chess/types.hpp"

namespace chess
{

// A move packed into 16 bits:
//   bits  0-5  from square
//   bits  6-11 to square
//   bits 12-15 flags (see Move::Flag)
// Castling is encoded as the king's two square move (e1g1, e1c1, ...).
class Move
{
  public:
    enum Flag : std::uint8_t
    {
        Quiet = 0,
        DoublePush = 1,
        KingCastle = 2,
        QueenCastle = 3,
        Capture = 4,
        EnPassant = 5,
        // 6 and 7 unused
        PromoKnight = 8,
        PromoBishop = 9,
        PromoRook = 10,
        PromoQueen = 11,
        PromoKnightCapture = 12,
        PromoBishopCapture = 13,
        PromoRookCapture = 14,
        PromoQueenCapture = 15,
    };

    // Trivial so MoveList storage is not zero filled on every construction;
    // use Move{} or Move::none() for the null move.
    Move() noexcept = default;
    constexpr Move(Square from, Square to, Flag flag = Quiet) noexcept
        : data_(static_cast<std::uint16_t>(from | (to << 6) | (flag << 12)))
    {
    }

    static constexpr Move none() noexcept { return Move{A1, A1}; }

    [[nodiscard]] constexpr Square from() const noexcept { return static_cast<Square>(data_ & 0x3F); }
    [[nodiscard]] constexpr Square to() const noexcept { return static_cast<Square>((data_ >> 6) & 0x3F); }
    [[nodiscard]] constexpr Flag flag() const noexcept { return static_cast<Flag>(data_ >> 12); }

    [[nodiscard]] constexpr bool is_capture() const noexcept { return (data_ >> 12) & Capture; }
    [[nodiscard]] constexpr bool is_promotion() const noexcept { return (data_ >> 12) & 8; }
    [[nodiscard]] constexpr bool is_castle() const noexcept { return flag() == KingCastle || flag() == QueenCastle; }
    [[nodiscard]] constexpr bool is_en_passant() const noexcept { return flag() == EnPassant; }
    [[nodiscard]] constexpr bool is_quiet() const noexcept { return !is_capture() && !is_promotion(); }

    // Knight, Bishop, Rook or Queen. Only valid for promotions.
    [[nodiscard]] constexpr PieceType promotion_type() const noexcept
    {
        return static_cast<PieceType>(Knight + ((data_ >> 12) & 3));
    }

    [[nodiscard]] constexpr std::uint16_t raw() const noexcept { return data_; }
    [[nodiscard]] constexpr bool is_none() const noexcept { return data_ == 0; }
    constexpr explicit operator bool() const noexcept { return data_ != 0; }

    constexpr bool operator==(const Move&) const noexcept = default;

  private:
    std::uint16_t data_;
};

constexpr Move::Flag promotion_flag(PieceType promo, bool capture) noexcept
{
    return static_cast<Move::Flag>(8 + (capture ? 4 : 0) + (promo - Knight));
}

// Coordinate notation (e2e4, e7e8q). Does not need a position.
std::string to_uci(Move m);

// Fixed capacity move container; lives on the stack, no allocations.
class MoveList
{
  public:
    constexpr void push_back(Move m) noexcept { moves_[size_++] = m; }
    constexpr void clear() noexcept { size_ = 0; }

    [[nodiscard]] constexpr std::size_t size() const noexcept { return size_; }
    [[nodiscard]] constexpr bool empty() const noexcept { return size_ == 0; }

    [[nodiscard]] constexpr Move& operator[](std::size_t i) noexcept { return moves_[i]; }
    [[nodiscard]] constexpr const Move& operator[](std::size_t i) const noexcept { return moves_[i]; }

    [[nodiscard]] constexpr Move* begin() noexcept { return moves_.data(); }
    [[nodiscard]] constexpr Move* end() noexcept { return moves_.data() + size_; }
    [[nodiscard]] constexpr const Move* begin() const noexcept { return moves_.data(); }
    [[nodiscard]] constexpr const Move* end() const noexcept { return moves_.data() + size_; }

    [[nodiscard]] constexpr bool contains(Move m) const noexcept
    {
        for (Move x : *this)
            if (x == m)
                return true;
        return false;
    }

  private:
    std::array<Move, MaxMoves> moves_;
    std::size_t size_ = 0;
};

} // namespace chess
