#include "chess/game.hpp"

#include <format>

#include "chess/movegen.hpp"
#include "chess/notation.hpp"

namespace chess
{

std::string_view to_string(GameResult r)
{
    switch (r)
    {
    case GameResult::Ongoing: return "*";
    case GameResult::WhiteWins: return "1-0";
    case GameResult::BlackWins: return "0-1";
    case GameResult::Draw: return "1/2-1/2";
    }
    return "*";
}

std::string_view to_string(GameEndReason r)
{
    switch (r)
    {
    case GameEndReason::None: return "";
    case GameEndReason::Checkmate: return "checkmate";
    case GameEndReason::Stalemate: return "stalemate";
    case GameEndReason::FiftyMoveRule: return "fifty move rule";
    case GameEndReason::ThreefoldRepetition: return "threefold repetition";
    case GameEndReason::InsufficientMaterial: return "insufficient material";
    }
    return "";
}

Game::Game() : Game(Position{})
{
}

Game::Game(Position start) : pos_(std::move(start)), start_fen_(pos_.fen())
{
    refresh();
}

std::expected<Game, std::string> Game::from_fen(std::string_view fen)
{
    auto pos = Position::from_fen(fen);
    if (!pos)
        return std::unexpected(pos.error());
    return Game(std::move(*pos));
}

std::expected<void, std::string> Game::load_fen(std::string_view fen)
{
    auto game = from_fen(fen);
    if (!game)
        return std::unexpected(game.error());
    *this = std::move(*game);
    return {};
}

void Game::reset()
{
    *this = Game();
}

void Game::refresh()
{
    legal_.clear();
    generate(pos_, legal_);

    status_ = {};
    if (legal_.empty())
    {
        if (pos_.in_check())
            status_ = {pos_.side_to_move() == White ? GameResult::BlackWins : GameResult::WhiteWins,
                       GameEndReason::Checkmate};
        else
            status_ = {GameResult::Draw, GameEndReason::Stalemate};
    }
    else if (pos_.is_insufficient_material())
        status_ = {GameResult::Draw, GameEndReason::InsufficientMaterial};
    else if (pos_.is_fifty_move_draw())
        status_ = {GameResult::Draw, GameEndReason::FiftyMoveRule};
    else if (pos_.is_repetition(2))
        status_ = {GameResult::Draw, GameEndReason::ThreefoldRepetition};
}

std::vector<Move> Game::legal_moves_from(Square from) const
{
    std::vector<Move> result;
    for (Move m : legal_)
        if (m.from() == from)
            result.push_back(m);
    return result;
}

void Game::push_move(Move m)
{
    PlayedMove record;
    record.move = m;
    record.san = to_san(pos_, m);
    record.piece = pos_.piece_on(m.from());
    if (m.is_en_passant())
        record.captured = make_piece(~pos_.side_to_move(), Pawn);
    else if (m.is_capture())
        record.captured = pos_.piece_on(m.to());

    pos_.make_move(m);
    record.fen_after = pos_.fen();
    history_.push_back(std::move(record));
    refresh();
}

bool Game::play(Move m)
{
    if (status_.is_over() || !is_legal(m))
        return false;

    // Keep the redo line if the move is the one that was undone.
    if (!redo_.empty() && redo_.back() == m)
        redo_.pop_back();
    else
        redo_.clear();

    push_move(m);
    return true;
}

std::expected<Move, std::string> Game::play(std::string_view text)
{
    if (status_.is_over())
        return std::unexpected(std::format("the game is over ({})", to_string(status_.reason)));
    auto m = parse_move(pos_, text);
    if (!m)
        return m;
    play(*m);
    return m;
}

bool Game::undo()
{
    if (history_.empty())
        return false;
    const Move m = history_.back().move;
    history_.pop_back();
    pos_.unmake_move(m);
    redo_.push_back(m);
    refresh();
    return true;
}

bool Game::redo()
{
    if (redo_.empty())
        return false;
    const Move m = redo_.back();
    redo_.pop_back();
    push_move(m);
    return true;
}

std::string Game::pgn_movetext() const
{
    std::string out;
    const auto start = Position::from_fen(start_fen_);
    int ply = start ? start->game_ply() : 0;

    for (std::size_t i = 0; i < history_.size(); ++i, ++ply)
    {
        if (ply % 2 == 0)
            out += std::format("{}. ", ply / 2 + 1);
        else if (i == 0)
            out += std::format("{}... ", ply / 2 + 1);
        out += history_[i].san;
        out += ' ';
    }
    out += to_string(status_.result);
    return out;
}

std::string Game::pgn(std::string_view white, std::string_view black) const
{
    std::string out;
    out += "[Event \"Casual game\"]\n[Site \"?\"]\n[Date \"????.??.??\"]\n[Round \"?\"]\n";
    out += std::format("[White \"{}\"]\n[Black \"{}\"]\n[Result \"{}\"]\n", white, black, to_string(status_.result));
    if (start_fen_ != StartFen)
        out += std::format("[SetUp \"1\"]\n[FEN \"{}\"]\n", start_fen_);
    out += '\n';
    out += pgn_movetext();
    out += '\n';
    return out;
}

} // namespace chess
