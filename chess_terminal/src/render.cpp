#include "render.hpp"

#include <array>
#include <format>
#include <string_view>

namespace term
{

using namespace chess;

namespace
{

// Solid glyphs for both sides; the colour is done with the ANSI foreground.
constexpr std::array<std::string_view, 6> SolidGlyphs = {"♟", "♞", "♝", "♜", "♛", "♚"};
constexpr std::array<std::string_view, 6> WhiteGlyphs = {"♙", "♘", "♗", "♖", "♕", "♔"};
constexpr std::string_view Letters = "PNBRQKpnbrqk";

struct Rgb
{
    int r, g, b;
};

constexpr Rgb LightSquare{240, 217, 181};
constexpr Rgb DarkSquare{181, 136, 99};
constexpr Rgb LightHighlight{205, 210, 106};
constexpr Rgb DarkHighlight{170, 162, 58};
constexpr Rgb CheckHighlight{220, 70, 60};
constexpr Rgb WhitePiece{255, 255, 255};
constexpr Rgb BlackPiece{20, 20, 20};

std::string bg(Rgb c)
{
    return std::format("\x1b[48;2;{};{};{}m", c.r, c.g, c.b);
}

std::string fg(Rgb c)
{
    return std::format("\x1b[38;2;{};{};{}m", c.r, c.g, c.b);
}

constexpr std::string_view Reset = "\x1b[0m";

} // namespace

std::string render_board(const Game& game, const RenderOptions& options)
{
    const Position& pos = game.position();
    const PlayedMove* last = game.last_move();
    const Square check_square = pos.in_check() ? pos.king_square(pos.side_to_move()) : NoSquare;

    std::string out;
    for (int row = 0; row < 8; ++row)
    {
        const int rank = options.flipped ? row : 7 - row;
        out += std::format(" {} ", rank + 1);
        for (int col = 0; col < 8; ++col)
        {
            const int file = options.flipped ? 7 - col : col;
            const Square s = make_square(file, rank);
            const Piece p = pos.piece_on(s);
            const bool light = (file + rank) % 2 != 0;
            const bool highlighted = last && (last->move.from() == s || last->move.to() == s);

            std::string glyph;
            if (p == NoPiece)
                glyph = " ";
            else if (!options.unicode)
                glyph = std::string(1, Letters[p]);
            else if (options.color)
                glyph = std::string(SolidGlyphs[type_of(p)]);
            else
                glyph = std::string(color_of(p) == White ? WhiteGlyphs[type_of(p)] : SolidGlyphs[type_of(p)]);

            if (options.color)
            {
                Rgb square = light ? LightSquare : DarkSquare;
                if (highlighted)
                    square = light ? LightHighlight : DarkHighlight;
                if (s == check_square)
                    square = CheckHighlight;
                out += bg(square);
                if (p != NoPiece)
                    out += fg(color_of(p) == White ? WhitePiece : BlackPiece);
                out += std::format(" {} ", glyph);
                out += Reset;
            }
            else
            {
                if (p == NoPiece)
                    glyph = light ? " " : ".";
                out += std::format(" {} ", glyph);
            }
        }
        out += '\n';
    }

    out += "   ";
    for (int col = 0; col < 8; ++col)
        out += std::format(" {} ", static_cast<char>('a' + (options.flipped ? 7 - col : col)));
    out += '\n';
    return out;
}

} // namespace term
