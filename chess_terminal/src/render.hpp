#pragma once

#include <string>

#include "chess/game.hpp"

namespace term
{

struct RenderOptions
{
    bool unicode = true;  // chess glyphs instead of letters
    bool color = true;    // ANSI 24 bit colors
    bool flipped = false; // black at the bottom
};

// Renders the board of a game (with last move / check highlighting).
std::string render_board(const chess::Game& game, const RenderOptions& options);

} // namespace term
