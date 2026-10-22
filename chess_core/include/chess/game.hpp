#pragma once

#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "chess/move.hpp"
#include "chess/position.hpp"

namespace chess
{

enum class GameResult
{
    Ongoing,
    WhiteWins,
    BlackWins,
    Draw,
};

enum class GameEndReason
{
    None,
    Checkmate,
    Stalemate,
    FiftyMoveRule,
    ThreefoldRepetition,
    InsufficientMaterial,
};

struct GameStatus
{
    GameResult result = GameResult::Ongoing;
    GameEndReason reason = GameEndReason::None;

    [[nodiscard]] bool is_over() const noexcept { return result != GameResult::Ongoing; }
};

std::string_view to_string(GameResult r);
std::string_view to_string(GameEndReason r);

// A move as it was played, with everything a frontend wants to display.
struct PlayedMove
{
    Move move;
    std::string san;
    Piece piece = NoPiece;    // the moving piece
    Piece captured = NoPiece; // NoPiece for non captures
    std::string fen_after;
};

// High level game API used by the frontends: validated moves, history with
// undo / redo, cached legal moves and game termination.
class Game
{
  public:
    Game();
    explicit Game(Position start);

    static std::expected<Game, std::string> from_fen(std::string_view fen);

    // Replaces the game with a new start position. On error the game is unchanged.
    std::expected<void, std::string> load_fen(std::string_view fen);
    void reset();

    [[nodiscard]] const Position& position() const noexcept { return pos_; }
    [[nodiscard]] Color side_to_move() const noexcept { return pos_.side_to_move(); }
    [[nodiscard]] const MoveList& legal_moves() const noexcept { return legal_; }
    [[nodiscard]] bool is_legal(Move m) const noexcept { return legal_.contains(m); }
    // Legal moves starting at a square (for click / drag highlighting).
    [[nodiscard]] std::vector<Move> legal_moves_from(Square from) const;

    // Plays a validated move. Returns false (and does nothing) if it is illegal
    // or the game is already over.
    bool play(Move m);
    // Parses SAN or UCI text and plays it.
    std::expected<Move, std::string> play(std::string_view text);

    bool undo();
    bool redo();
    [[nodiscard]] bool can_undo() const noexcept { return !history_.empty(); }
    [[nodiscard]] bool can_redo() const noexcept { return !redo_.empty(); }
    // Moves that redo() would replay, in playing order.
    [[nodiscard]] std::vector<Move> redo_line() const { return {redo_.rbegin(), redo_.rend()}; }

    [[nodiscard]] std::span<const PlayedMove> history() const noexcept { return history_; }
    [[nodiscard]] const PlayedMove* last_move() const noexcept { return history_.empty() ? nullptr : &history_.back(); }
    [[nodiscard]] const std::string& start_fen() const noexcept { return start_fen_; }

    [[nodiscard]] GameStatus status() const noexcept { return status_; }

    // Movetext with move numbers ("1. e4 e5 2. Nf3 ...") and the result.
    [[nodiscard]] std::string pgn_movetext() const;
    // Complete PGN including the seven tag roster (and FEN tags for custom starts).
    [[nodiscard]] std::string pgn(std::string_view white = "?", std::string_view black = "?") const;

  private:
    void refresh();
    void push_move(Move m);

    Position pos_;
    std::string start_fen_;
    MoveList legal_;
    std::vector<PlayedMove> history_;
    std::vector<Move> redo_; // most recently undone move last
    GameStatus status_;
};

} // namespace chess
