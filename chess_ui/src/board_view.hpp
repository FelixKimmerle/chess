#pragma once

#include <array>
#include <optional>
#include <vector>

#include <imgui.h>

#include "chess/game.hpp"
#include "piece_textures.hpp"

namespace ui
{

struct BoardStyle
{
    ImVec4 light{0.94f, 0.85f, 0.71f, 1.0f};
    ImVec4 dark{0.71f, 0.53f, 0.39f, 1.0f};
    ImVec4 last_move{0.80f, 0.82f, 0.25f, 0.50f};
    ImVec4 selected{0.25f, 0.55f, 0.95f, 0.45f};
    ImVec4 check{0.95f, 0.15f, 0.10f, 0.75f};
    ImVec4 hint{0.08f, 0.08f, 0.08f, 0.28f};
    ImVec4 overlay{0.10f, 0.75f, 0.95f, 0.45f};
    bool coordinates = true;
    bool legal_hints = true;
    bool animate = true;
    float animation_seconds = 0.15f;
    bool flipped = false;
};

// Extra information drawn on top of the board.
struct BoardOverlay
{
    chess::Bitboard squares = 0; // tinted squares (bitboard debugging)
    // Eval bar. Its presence changes the board layout, so callers should keep
    // `eval_bar` stable (a setting), not tie it to whether a value is available.
    bool eval_bar = false;
    float eval_white = 0;             // centipawns from white's view
    std::optional<chess::Move> arrow; // e.g. the engine's best move
};

// Interactive board widget: draws a Game, handles drag & drop / click-click
// input, promotion selection and move animations.
class BoardView
{
  public:
    // Draws into the current window. Returns a legal move the user entered
    // (the caller decides whether to play it). `interactive` = user may move.
    std::optional<chess::Move> draw(const chess::Game& game, const PieceTextures& pieces, const BoardStyle& style,
                                    const BoardOverlay& overlay, bool interactive);

    // Setup mode: draws an editable piece array. Left click places `brush`
    // (NoPiece = erase), right click erases, dragging moves pieces.
    void draw_editor(std::array<chess::Piece, 64>& board, chess::Piece brush, const PieceTextures& pieces,
                     const BoardStyle& style);

    // Slides `piece` from `from` to `to` (plus a second piece for castling).
    void animate(chess::Piece piece, chess::Square from, chess::Square to, chess::Piece piece2 = chess::NoPiece,
                 chess::Square from2 = chess::NoSquare, chess::Square to2 = chess::NoSquare);
    // Convenience: animation for a move played on `before`, or taken back (`reverse`).
    void animate_move(const chess::Position& before, chess::Move m, bool reverse = false);

    void cancel_interaction();

    // Screen position of a square's centre as of the last draw (for tests).
    [[nodiscard]] std::optional<ImVec2> square_center(chess::Square s) const;
    [[nodiscard]] bool promotion_pending() const noexcept { return !promotion_choices_.empty(); }

  private:
    struct Geometry
    {
        ImVec2 origin;    // top left corner of the board
        float square = 0; // size of one square
        bool flipped = false;

        [[nodiscard]] ImVec2 square_min(chess::Square s) const;
        [[nodiscard]] std::optional<chess::Square> square_at(ImVec2 p) const;
    };

    struct Slide
    {
        chess::Piece piece = chess::NoPiece;
        chess::Square from = chess::NoSquare;
        chess::Square to = chess::NoSquare;
    };

    Geometry layout(bool eval_bar, bool flipped) const;
    void draw_squares(ImDrawList* dl, const Geometry& g, const BoardStyle& style) const;
    void draw_coordinates(ImDrawList* dl, const Geometry& g, const BoardStyle& style) const;
    void draw_eval_bar(ImDrawList* dl, const Geometry& g, float eval_white) const;
    void draw_arrow(ImDrawList* dl, const Geometry& g, chess::Move m, ImU32 color) const;
    [[nodiscard]] bool animating(chess::Square s) const;
    void draw_animations(ImDrawList* dl, const Geometry& g, const PieceTextures& pieces);

    std::optional<chess::Move> handle_input(const chess::Game& game, const Geometry& g);
    std::optional<chess::Move> try_move(const chess::Game& game, chess::Square from, chess::Square to);

    // interaction state
    chess::Square selected_ = chess::NoSquare;
    bool dragging_ = false;
    bool drag_started_on_selected_ = false;
    std::vector<chess::Move> promotion_choices_;
    bool open_promotion_popup_ = false;

    // animation state
    std::array<Slide, 2> slides_{};
    double animation_start_ = 0;
    float animation_duration_ = 0;

    // editor drag state
    chess::Square editor_drag_from_ = chess::NoSquare;

    std::optional<Geometry> last_geometry_;
};

} // namespace ui
