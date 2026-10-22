#pragma once

#include "chess/position.hpp"

namespace chess
{

// Centipawn values used by evaluation and move ordering.
inline constexpr int PieceValue[7] = {100, 320, 330, 500, 900, 0, 0};

// Static evaluation in centipawns from the side to move's point of view.
// Material + piece-square tables (Tomasz Michniewski's "Simplified Evaluation
// Function") with a tapered king / pawn term, bishop pair and passed pawns.
int evaluate(const Position& pos);

} // namespace chess
