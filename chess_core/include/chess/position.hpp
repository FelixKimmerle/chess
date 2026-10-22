#pragma once

#include <array>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

#include "chess/attacks.hpp"
#include "chess/bitboard.hpp"
#include "chess/move.hpp"
#include "chess/types.hpp"

namespace chess
{

inline constexpr std::string_view StartFen = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";

// Low level board representation: bitboards + mailbox, incremental make/unmake
// and Zobrist hashing. Moves passed to make_move() must be legal (see movegen.hpp);
// use chess::Game for a checked, higher level interface.
class Position
{
  public:
    // Starting position.
    Position();

    static std::expected<Position, std::string> from_fen(std::string_view fen);
    [[nodiscard]] std::string fen() const;

    // --- board queries -----------------------------------------------------
    [[nodiscard]] Bitboard pieces() const noexcept { return by_color_[White] | by_color_[Black]; }
    [[nodiscard]] Bitboard pieces(Color c) const noexcept { return by_color_[c]; }
    [[nodiscard]] Bitboard pieces(PieceType pt) const noexcept { return by_type_[pt]; }
    [[nodiscard]] Bitboard pieces(PieceType a, PieceType b) const noexcept { return by_type_[a] | by_type_[b]; }
    [[nodiscard]] Bitboard pieces(Color c, PieceType pt) const noexcept { return by_color_[c] & by_type_[pt]; }
    [[nodiscard]] Bitboard pieces(Color c, PieceType a, PieceType b) const noexcept
    {
        return by_color_[c] & (by_type_[a] | by_type_[b]);
    }
    [[nodiscard]] Piece piece_on(Square s) const noexcept { return board_[s]; }
    [[nodiscard]] bool empty(Square s) const noexcept { return board_[s] == NoPiece; }
    [[nodiscard]] Square king_square(Color c) const noexcept { return lsb(pieces(c, King)); }

    // --- game state --------------------------------------------------------
    [[nodiscard]] Color side_to_move() const noexcept { return side_; }
    [[nodiscard]] CastlingRights castling_rights() const noexcept { return st_.castling; }
    // En passant target square, only set if a pawn can actually (pseudo-legally) capture.
    [[nodiscard]] Square ep_square() const noexcept { return st_.ep; }
    [[nodiscard]] int halfmove_clock() const noexcept { return st_.halfmove; }
    [[nodiscard]] int fullmove_number() const noexcept { return 1 + game_ply_ / 2; }
    [[nodiscard]] int game_ply() const noexcept { return game_ply_; }
    [[nodiscard]] Key hash() const noexcept { return st_.key; }
    // Ply count since the position was set up (number of moves on the undo stack).
    [[nodiscard]] int ply() const noexcept { return static_cast<int>(history_.size()); }

    // --- attacks -----------------------------------------------------------
    [[nodiscard]] Bitboard checkers() const noexcept { return st_.checkers; }
    [[nodiscard]] bool in_check() const noexcept { return st_.checkers != 0; }
    // All pieces of both colors attacking square s given an occupancy.
    [[nodiscard]] Bitboard attackers_to(Square s, Bitboard occupied) const noexcept;
    [[nodiscard]] Bitboard attackers_to(Square s) const noexcept { return attackers_to(s, pieces()); }
    [[nodiscard]] bool is_attacked(Square s, Color by) const noexcept;
    // Every square attacked by side c (debug / visualisation helper, not used by movegen).
    [[nodiscard]] Bitboard attack_map(Color c) const noexcept;
    // Pieces of side c that are pinned against their own king.
    [[nodiscard]] Bitboard pinned(Color c) const noexcept;
    // Piece type that a move would capture (NoPieceType for quiet moves).
    [[nodiscard]] PieceType captured_type(Move m) const noexcept;
    [[nodiscard]] bool gives_check(Move m);

    // --- make / unmake -----------------------------------------------------
    void make_move(Move m);
    void unmake_move(Move m);
    void make_null_move();
    void unmake_null_move();

    // --- draw detection ----------------------------------------------------
    // Did the current position occur before? count = 1 for "once" (search),
    // 2 for a real threefold repetition.
    [[nodiscard]] bool is_repetition(int count = 1) const noexcept;
    [[nodiscard]] bool is_fifty_move_draw() const noexcept { return st_.halfmove >= 100; }
    [[nodiscard]] bool is_insufficient_material() const noexcept;

    // Pretty ascii board (debugging).
    [[nodiscard]] std::string to_string() const;

  private:
    struct State
    {
        Key key = 0;
        Bitboard checkers = 0;
        CastlingRights castling = NoCastling;
        Square ep = NoSquare;
        int halfmove = 0;
        int plies_from_null = 0;
        Piece captured = NoPiece;
    };

    struct Empty
    {
    };
    explicit Position(Empty) {}

    void clear();
    void put_piece(Piece p, Square s) noexcept;
    void remove_piece(Square s) noexcept;
    void move_piece(Square from, Square to) noexcept;
    void set_ep_if_capturable(Square ep_square) noexcept;
    [[nodiscard]] Key compute_hash() const noexcept;
    [[nodiscard]] Bitboard compute_checkers() const noexcept;

    std::array<Piece, 64> board_{};
    std::array<Bitboard, 6> by_type_{};
    std::array<Bitboard, 2> by_color_{};
    Color side_ = White;
    int game_ply_ = 0;
    State st_{};
    std::vector<State> history_;
};

namespace zobrist
{
struct Keys
{
    std::array<std::array<Key, 64>, 12> piece_square;
    std::array<Key, 16> castling;
    std::array<Key, 8> ep_file;
    Key side;
};

const Keys& keys() noexcept;
} // namespace zobrist

} // namespace chess
