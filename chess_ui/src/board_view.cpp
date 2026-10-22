#include "board_view.hpp"

#include <algorithm>
#include <cmath>

#include "chess/movegen.hpp"

namespace ui
{

using namespace chess;

namespace
{

constexpr const char* PieceLetters = "PNBRQKpnbrqk";

ImU32 to_u32(const ImVec4& c)
{
    return ImGui::ColorConvertFloat4ToU32(c);
}

float ease_out_cubic(float t)
{
    const float u = 1.0f - t;
    return 1.0f - u * u * u;
}

// Draws a piece image, or a letter when no textures could be loaded.
void draw_piece(ImDrawList* dl, const PieceTextures& pieces, Piece p, ImVec2 min, float size,
                ImU32 tint = IM_COL32_WHITE)
{
    if (p == NoPiece)
        return;
    if (pieces.loaded())
    {
        const float pad = size * 0.04f;
        pieces.draw(dl, p, ImVec2(min.x + pad, min.y + pad), ImVec2(min.x + size - pad, min.y + size - pad), tint);
        return;
    }
    const char text[2] = {PieceLetters[p], 0};
    const float font_size = size * 0.7f;
    ImFont* font = ImGui::GetFont();
    const ImVec2 ts = font->CalcTextSizeA(font_size, FLT_MAX, 0.0f, text);
    const ImU32 col = color_of(p) == White ? IM_COL32(255, 255, 255, 255) : IM_COL32(15, 15, 15, 255);
    dl->AddText(font, font_size, ImVec2(min.x + (size - ts.x) / 2, min.y + (size - ts.y) / 2), col, text);
}

} // namespace

// ---------------------------------------------------------------------------
// Geometry
// ---------------------------------------------------------------------------

ImVec2 BoardView::Geometry::square_min(Square s) const
{
    const int col = flipped ? 7 - file_of(s) : file_of(s);
    const int row = flipped ? rank_of(s) : 7 - rank_of(s);
    return ImVec2(origin.x + static_cast<float>(col) * square, origin.y + static_cast<float>(row) * square);
}

std::optional<Square> BoardView::Geometry::square_at(ImVec2 p) const
{
    const float fx = (p.x - origin.x) / square;
    const float fy = (p.y - origin.y) / square;
    if (fx < 0 || fy < 0 || fx >= 8 || fy >= 8)
        return std::nullopt;
    const int col = static_cast<int>(fx);
    const int row = static_cast<int>(fy);
    const int file = flipped ? 7 - col : col;
    const int rank = flipped ? row : 7 - row;
    return make_square(file, rank);
}

BoardView::Geometry BoardView::layout(bool eval_bar, bool flipped) const
{
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const ImVec2 cursor = ImGui::GetCursorScreenPos();
    const float bar = eval_bar ? std::max(10.0f, std::min(avail.x, avail.y) * 0.035f) : 0.0f;
    const float gap = eval_bar ? bar * 0.4f : 0.0f;
    const float size = std::max(64.0f, std::min(avail.x - bar - gap, avail.y));

    Geometry g;
    g.square = std::floor(size / 8.0f);
    const float board = g.square * 8.0f;
    const float total = board + bar + gap;
    g.origin = ImVec2(std::floor(cursor.x + std::max(0.0f, (avail.x - total) / 2) + bar + gap),
                      std::floor(cursor.y + std::max(0.0f, (avail.y - board) / 2)));
    g.flipped = flipped;
    return g;
}

// ---------------------------------------------------------------------------
// Drawing helpers
// ---------------------------------------------------------------------------

void BoardView::draw_squares(ImDrawList* dl, const Geometry& g, const BoardStyle& style) const
{
    const ImU32 light = to_u32(style.light);
    const ImU32 dark = to_u32(style.dark);
    for (int s = 0; s < 64; ++s)
    {
        const auto sq = static_cast<Square>(s);
        const ImVec2 min = g.square_min(sq);
        const bool is_light = (file_of(sq) + rank_of(sq)) % 2 != 0;
        dl->AddRectFilled(min, ImVec2(min.x + g.square, min.y + g.square), is_light ? light : dark);
    }
}

void BoardView::draw_coordinates(ImDrawList* dl, const Geometry& g, const BoardStyle& style) const
{
    if (!style.coordinates)
        return;
    ImFont* font = ImGui::GetFont();
    const float font_size = std::max(9.0f, g.square * 0.18f);
    const float pad = g.square * 0.05f;
    for (int i = 0; i < 8; ++i)
    {
        // Files along the bottom edge, ranks along the left edge (lichess style).
        const Square file_sq = make_square(i, g.flipped ? 7 : 0);
        const Square rank_sq = make_square(g.flipped ? 7 : 0, i);
        const char file_text[2] = {static_cast<char>('a' + i), 0};
        const char rank_text[2] = {static_cast<char>('1' + i), 0};

        // Text colour = colour of the opposite square for contrast.
        auto contrast = [&](Square s) {
            return to_u32((file_of(s) + rank_of(s)) % 2 != 0 ? style.dark : style.light);
        };

        const ImVec2 fmin = g.square_min(file_sq);
        const ImVec2 fsize = font->CalcTextSizeA(font_size, FLT_MAX, 0, file_text);
        dl->AddText(font, font_size, ImVec2(fmin.x + g.square - fsize.x - pad, fmin.y + g.square - fsize.y - pad / 2),
                    contrast(file_sq), file_text);
        const ImVec2 rmin = g.square_min(rank_sq);
        dl->AddText(font, font_size, ImVec2(rmin.x + pad, rmin.y + pad / 2), contrast(rank_sq), rank_text);
    }
}

void BoardView::draw_eval_bar(ImDrawList* dl, const Geometry& g, float eval_white) const
{
    const float board = g.square * 8.0f;
    const float bar = std::max(10.0f, board * 0.035f);
    const ImVec2 min(g.origin.x - bar - bar * 0.4f, g.origin.y);
    const ImVec2 max(min.x + bar, min.y + board);

    // Logistic mapping of centipawns to the white share of the bar.
    const float white_share = 1.0f / (1.0f + std::exp(-eval_white / 250.0f));
    const float split = g.flipped ? min.y + board * white_share : max.y - board * white_share;

    dl->AddRectFilled(min, max, IM_COL32(40, 40, 40, 255));
    if (g.flipped)
        dl->AddRectFilled(min, ImVec2(max.x, split), IM_COL32(235, 235, 235, 255));
    else
        dl->AddRectFilled(ImVec2(min.x, split), max, IM_COL32(235, 235, 235, 255));
    dl->AddLine(ImVec2(min.x, (min.y + max.y) / 2), ImVec2(max.x, (min.y + max.y) / 2), IM_COL32(200, 60, 60, 200));
}

void BoardView::draw_arrow(ImDrawList* dl, const Geometry& g, Move m, ImU32 color) const
{
    const float half = g.square / 2;
    const ImVec2 a = g.square_min(m.from());
    const ImVec2 b = g.square_min(m.to());
    const ImVec2 from(a.x + half, a.y + half);
    const ImVec2 to(b.x + half, b.y + half);
    const float dx = to.x - from.x;
    const float dy = to.y - from.y;
    const float len = std::sqrt(dx * dx + dy * dy);
    if (len < 1)
        return;
    const ImVec2 dir(dx / len, dy / len);
    const ImVec2 normal(-dir.y, dir.x);
    const float head = g.square * 0.35f;
    const float width = g.square * 0.12f;
    const ImVec2 base(to.x - dir.x * head, to.y - dir.y * head);
    dl->AddLine(from, base, color, width);
    dl->AddTriangleFilled(to, ImVec2(base.x + normal.x * head * 0.6f, base.y + normal.y * head * 0.6f),
                          ImVec2(base.x - normal.x * head * 0.6f, base.y - normal.y * head * 0.6f), color);
}

// ---------------------------------------------------------------------------
// Animation
// ---------------------------------------------------------------------------

void BoardView::animate(Piece piece, Square from, Square to, Piece piece2, Square from2, Square to2)
{
    slides_[0] = {piece, from, to};
    slides_[1] = {piece2, from2, to2};
    animation_start_ = ImGui::GetTime();
    animation_duration_ = -1; // picked up from the style on the next draw
}

void BoardView::animate_move(const Position& before, Move m, bool reverse)
{
    Piece piece = before.piece_on(m.from());
    if (reverse && m.is_promotion())
        piece = make_piece(color_of(piece), Pawn);
    else if (!reverse && m.is_promotion())
        piece = make_piece(color_of(piece), m.promotion_type());

    Piece rook = NoPiece;
    Square rook_from = NoSquare;
    Square rook_to = NoSquare;
    if (m.is_castle())
    {
        const bool king_side = m.flag() == Move::KingCastle;
        rook = make_piece(color_of(piece), Rook);
        rook_from = king_side ? m.to() + 1 : m.to() - 2;
        rook_to = king_side ? m.to() - 1 : m.to() + 1;
    }
    if (reverse)
        animate(piece, m.to(), m.from(), rook, rook_to, rook_from);
    else
        animate(piece, m.from(), m.to(), rook, rook_from, rook_to);
}

bool BoardView::animating(Square s) const
{
    if (animation_duration_ == 0)
        return false;
    for (const auto& slide : slides_)
        if (slide.piece != NoPiece && slide.to == s)
            return true;
    return false;
}

void BoardView::draw_animations(ImDrawList* dl, const Geometry& g, const PieceTextures& pieces)
{
    if (animation_duration_ <= 0)
        return;
    const float t = static_cast<float>(ImGui::GetTime() - animation_start_) / animation_duration_;
    if (t >= 1.0f)
    {
        animation_duration_ = 0;
        return;
    }
    const float e = ease_out_cubic(t);
    for (const auto& slide : slides_)
    {
        if (slide.piece == NoPiece)
            continue;
        const ImVec2 a = g.square_min(slide.from);
        const ImVec2 b = g.square_min(slide.to);
        draw_piece(dl, pieces, slide.piece, ImVec2(a.x + (b.x - a.x) * e, a.y + (b.y - a.y) * e), g.square);
    }
}

// ---------------------------------------------------------------------------
// Input
// ---------------------------------------------------------------------------

std::optional<ImVec2> BoardView::square_center(Square s) const
{
    if (!last_geometry_)
        return std::nullopt;
    const ImVec2 min = last_geometry_->square_min(s);
    return ImVec2(min.x + last_geometry_->square / 2, min.y + last_geometry_->square / 2);
}

void BoardView::cancel_interaction()
{
    selected_ = NoSquare;
    dragging_ = false;
    promotion_choices_.clear();
}

std::optional<Move> BoardView::try_move(const Game& game, Square from, Square to)
{
    std::vector<Move> candidates;
    for (Move m : game.legal_moves())
        if (m.from() == from && m.to() == to)
            candidates.push_back(m);

    if (candidates.empty())
        return std::nullopt;
    if (candidates.size() == 1)
    {
        cancel_interaction();
        return candidates.front();
    }
    // Several moves between the same squares = promotion choice.
    promotion_choices_ = std::move(candidates);
    open_promotion_popup_ = true;
    dragging_ = false;
    return std::nullopt;
}

std::optional<Move> BoardView::handle_input(const Game& game, const Geometry& g)
{
    const Position& pos = game.position();
    const auto hovered_square = g.square_at(ImGui::GetIO().MousePos);
    const bool hovered = ImGui::IsItemHovered();
    auto own_piece = [&](Square s) {
        const Piece p = pos.piece_on(s);
        return p != NoPiece && color_of(p) == pos.side_to_move();
    };

    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
        cancel_interaction();

    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && hovered_square)
    {
        const Square s = *hovered_square;
        if (selected_ != NoSquare && s != selected_ && !own_piece(s))
        {
            // Click-click move
            auto m = try_move(game, selected_, s);
            if (!m && promotion_choices_.empty())
                cancel_interaction();
            return m;
        }
        if (own_piece(s))
        {
            drag_started_on_selected_ = s == selected_;
            selected_ = s;
            dragging_ = true;
        }
        else
            cancel_interaction();
    }

    if (dragging_ && ImGui::IsMouseReleased(ImGuiMouseButton_Left))
    {
        dragging_ = false;
        if (hovered_square && *hovered_square != selected_)
        {
            auto m = try_move(game, selected_, *hovered_square);
            if (!m && promotion_choices_.empty())
                cancel_interaction();
            return m;
        }
        if (hovered_square == selected_ && drag_started_on_selected_)
            cancel_interaction(); // second click on the same piece deselects
    }
    return std::nullopt;
}

// ---------------------------------------------------------------------------
// Main widget
// ---------------------------------------------------------------------------

std::optional<Move> BoardView::draw(const Game& game, const PieceTextures& pieces, const BoardStyle& style,
                                    const BoardOverlay& overlay, bool interactive)
{
    const Position& pos = game.position();
    if (animation_duration_ < 0)
        animation_duration_ = style.animate ? style.animation_seconds : 0.0f;

    const Geometry g = layout(overlay.eval_bar, style.flipped);
    last_geometry_ = g;
    const float board = g.square * 8.0f;

    // One invisible item over the whole board captures mouse input and
    // reserves layout space.
    ImGui::SetCursorScreenPos(g.origin);
    ImGui::InvisibleButton("##board", ImVec2(board, board),
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);

    std::optional<Move> result;
    if (interactive && !game.status().is_over())
        result = handle_input(game, g);
    else
        cancel_interaction();
    // The selection may refer to a piece that is gone (undo, engine move ...).
    if (selected_ != NoSquare &&
        (pos.piece_on(selected_) == NoPiece || color_of(pos.piece_on(selected_)) != pos.side_to_move()))
        cancel_interaction();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    draw_squares(dl, g, style);

    auto fill = [&](Square s, const ImVec4& color) {
        const ImVec2 min = g.square_min(s);
        dl->AddRectFilled(min, ImVec2(min.x + g.square, min.y + g.square), to_u32(color));
    };

    if (const PlayedMove* last = game.last_move())
    {
        fill(last->move.from(), style.last_move);
        fill(last->move.to(), style.last_move);
    }
    if (pos.in_check())
    {
        const ImVec2 min = g.square_min(pos.king_square(pos.side_to_move()));
        const ImVec2 center(min.x + g.square / 2, min.y + g.square / 2);
        const ImVec4 c = style.check;
        dl->AddCircleFilled(center, g.square * 0.5f, to_u32(ImVec4(c.x, c.y, c.z, c.w * 0.5f)), 32);
        dl->AddCircleFilled(center, g.square * 0.35f, to_u32(c), 32);
    }
    if (selected_ != NoSquare)
        fill(selected_, style.selected);
    for (Bitboard b = overlay.squares; b;)
        fill(pop_lsb(b), style.overlay);

    draw_coordinates(dl, g, style);
    if (overlay.eval_bar)
        draw_eval_bar(dl, g, overlay.eval_white);

    // Pieces (the dragged piece follows the mouse, animated ones slide).
    for (int s = 0; s < 64; ++s)
    {
        const auto sq = static_cast<Square>(s);
        if ((dragging_ && sq == selected_) || animating(sq))
            continue;
        draw_piece(dl, pieces, pos.piece_on(sq), g.square_min(sq), g.square);
    }

    if (style.legal_hints && selected_ != NoSquare)
    {
        for (Move m : game.legal_moves())
        {
            if (m.from() != selected_)
                continue;
            const ImVec2 min = g.square_min(m.to());
            const ImVec2 center(min.x + g.square / 2, min.y + g.square / 2);
            if (m.is_capture())
                dl->AddCircle(center, g.square * 0.44f, to_u32(style.hint), 32, g.square * 0.08f);
            else
                dl->AddCircleFilled(center, g.square * 0.15f, to_u32(style.hint), 24);
        }
    }

    if (overlay.arrow && *overlay.arrow)
        draw_arrow(dl, g, *overlay.arrow, IM_COL32(30, 120, 220, 170));

    draw_animations(dl, g, pieces);

    if (dragging_ && selected_ != NoSquare)
    {
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        if (auto s = g.square_at(mouse))
        {
            const ImVec2 min = g.square_min(*s);
            dl->AddRect(min, ImVec2(min.x + g.square, min.y + g.square), IM_COL32(255, 255, 255, 160), 0, 0,
                        std::max(2.0f, g.square * 0.04f));
        }
        const float size = g.square * 1.1f;
        draw_piece(ImGui::GetForegroundDrawList(), pieces, pos.piece_on(selected_),
                   ImVec2(mouse.x - size / 2, mouse.y - size / 2), size);
    }

    // Promotion selection
    if (open_promotion_popup_)
    {
        ImGui::OpenPopup("##promotion");
        open_promotion_popup_ = false;
    }
    if (ImGui::BeginPopup("##promotion"))
    {
        ImGui::TextUnformatted("Promote to");
        const float size = std::max(48.0f, g.square * 0.8f);
        for (Move m : promotion_choices_)
        {
            const Piece p = make_piece(pos.side_to_move(), m.promotion_type());
            ImGui::PushID(m.raw());
            if (pieces.button("##promo", p, size))
            {
                result = m;
                cancel_interaction();
                ImGui::CloseCurrentPopup();
            }
            ImGui::PopID();
            ImGui::SameLine();
        }
        ImGui::NewLine();
        ImGui::EndPopup();
    }
    else if (!promotion_choices_.empty() && !ImGui::IsPopupOpen("##promotion"))
    {
        cancel_interaction(); // popup dismissed
    }

    return result;
}

void BoardView::draw_editor(std::array<Piece, 64>& board, Piece brush, const PieceTextures& pieces,
                            const BoardStyle& style)
{
    const Geometry g = layout(false, style.flipped);
    const float size = g.square * 8.0f;
    ImGui::SetCursorScreenPos(g.origin);
    ImGui::InvisibleButton("##editor", ImVec2(size, size),
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);

    const auto hovered_square = g.square_at(ImGui::GetIO().MousePos);
    const bool hovered = ImGui::IsItemHovered();

    if (hovered && hovered_square)
    {
        const Square s = *hovered_square;
        if (ImGui::IsMouseDown(ImGuiMouseButton_Right))
            board[s] = NoPiece;
        else if (brush != NoPiece && ImGui::IsMouseDown(ImGuiMouseButton_Left))
            board[s] = brush;
        else if (brush == NoPiece && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && board[s] != NoPiece)
            editor_drag_from_ = s;
    }
    if (editor_drag_from_ != NoSquare && ImGui::IsMouseReleased(ImGuiMouseButton_Left))
    {
        if (hovered_square && *hovered_square != editor_drag_from_)
        {
            board[*hovered_square] = board[editor_drag_from_];
            board[editor_drag_from_] = NoPiece;
        }
        editor_drag_from_ = NoSquare;
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    draw_squares(dl, g, style);
    draw_coordinates(dl, g, style);
    for (int s = 0; s < 64; ++s)
    {
        const auto sq = static_cast<Square>(s);
        if (sq != editor_drag_from_)
            draw_piece(dl, pieces, board[sq], g.square_min(sq), g.square);
    }
    if (hovered && hovered_square && brush != NoPiece)
        draw_piece(dl, pieces, brush, g.square_min(*hovered_square), g.square, IM_COL32(255, 255, 255, 110));
    if (editor_drag_from_ != NoSquare)
    {
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        draw_piece(ImGui::GetForegroundDrawList(), pieces, board[editor_drag_from_],
                   ImVec2(mouse.x - g.square / 2, mouse.y - g.square / 2), g.square);
    }
}

} // namespace ui
