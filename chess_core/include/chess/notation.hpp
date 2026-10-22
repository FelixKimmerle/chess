#pragma once

#include <expected>
#include <string>
#include <string_view>

#include "chess/move.hpp"
#include "chess/position.hpp"

namespace chess
{

std::string square_to_string(Square s);
std::expected<Square, std::string> parse_square(std::string_view text);

// Coordinate notation: "e2e4", "e7e8q", castling as king move "e1g1".
std::expected<Move, std::string> parse_uci(const Position& pos, std::string_view text);

// Standard algebraic notation: "Nf3", "exd5", "O-O", "e8=Q+", "Qh4#".
// Takes a non-const position because check / mate detection plays the move
// (the position is restored before returning).
std::string to_san(Position& pos, Move m);

// Lenient SAN parser: accepts missing / superfluous capture markers,
// over-disambiguation, "0-0" for castling and an optional '=' before promotions.
std::expected<Move, std::string> parse_san(Position& pos, std::string_view text);

// Tries UCI first, then SAN.
std::expected<Move, std::string> parse_move(Position& pos, std::string_view text);

} // namespace chess
