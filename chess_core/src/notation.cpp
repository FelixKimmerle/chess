#include "chess/notation.hpp"

#include <cctype>
#include <format>
#include <optional>

#include "chess/movegen.hpp"

namespace chess
{

namespace
{

constexpr std::string_view SanPieceChars = "PNBRQK";

std::optional<PieceType> piece_from_char(char c)
{
    const auto idx = SanPieceChars.find(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
    if (idx == std::string_view::npos)
        return std::nullopt;
    return static_cast<PieceType>(idx);
}

bool is_file(char c)
{
    return c >= 'a' && c <= 'h';
}

bool is_rank(char c)
{
    return c >= '1' && c <= '8';
}

std::string_view trim(std::string_view s)
{
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front())))
        s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back())))
        s.remove_suffix(1);
    return s;
}

} // namespace

std::string square_to_string(Square s)
{
    if (!is_ok(s))
        return "-";
    return {static_cast<char>('a' + file_of(s)), static_cast<char>('1' + rank_of(s))};
}

std::expected<Square, std::string> parse_square(std::string_view text)
{
    if (text.size() != 2 || !is_file(text[0]) || !is_rank(text[1]))
        return std::unexpected(std::format("'{}' is not a square", text));
    return make_square(text[0] - 'a', text[1] - '1');
}

std::expected<Move, std::string> parse_uci(const Position& pos, std::string_view text)
{
    text = trim(text);
    if (text.size() != 4 && text.size() != 5)
        return std::unexpected(std::format("'{}' is not a UCI move", text));

    const auto from = parse_square(text.substr(0, 2));
    const auto to = parse_square(text.substr(2, 2));
    if (!from || !to)
        return std::unexpected(std::format("'{}' is not a UCI move", text));

    std::optional<PieceType> promo;
    if (text.size() == 5)
    {
        promo = piece_from_char(text[4]);
        if (!promo || *promo == Pawn || *promo == King)
            return std::unexpected(std::format("invalid promotion piece '{}'", text[4]));
    }

    for (Move m : legal_moves(pos))
    {
        if (m.from() != *from || m.to() != *to)
            continue;
        if (m.is_promotion() != promo.has_value())
            continue;
        if (promo && m.promotion_type() != *promo)
            continue;
        return m;
    }
    return std::unexpected(std::format("illegal move '{}'", text));
}

std::string to_san(Position& pos, Move m)
{
    std::string san;

    if (m.is_castle())
    {
        san = m.flag() == Move::KingCastle ? "O-O" : "O-O-O";
    }
    else
    {
        const PieceType pt = type_of(pos.piece_on(m.from()));
        if (pt == Pawn)
        {
            if (m.is_capture())
                san += static_cast<char>('a' + file_of(m.from()));
        }
        else
        {
            san += SanPieceChars[pt];

            // Disambiguation against other pieces of the same type reaching the same square.
            bool ambiguous = false;
            bool same_file = false;
            bool same_rank = false;
            for (Move other : legal_moves(pos))
            {
                if (other.to() != m.to() || other.from() == m.from() || type_of(pos.piece_on(other.from())) != pt)
                    continue;
                ambiguous = true;
                same_file |= file_of(other.from()) == file_of(m.from());
                same_rank |= rank_of(other.from()) == rank_of(m.from());
            }
            if (ambiguous)
            {
                if (!same_file)
                    san += static_cast<char>('a' + file_of(m.from()));
                else if (!same_rank)
                    san += static_cast<char>('1' + rank_of(m.from()));
                else
                    san += square_to_string(m.from());
            }
        }

        if (m.is_capture())
            san += 'x';
        san += square_to_string(m.to());

        if (m.is_promotion())
        {
            san += '=';
            san += SanPieceChars[m.promotion_type()];
        }
    }

    pos.make_move(m);
    if (pos.in_check())
        san += legal_moves(pos).empty() ? '#' : '+';
    pos.unmake_move(m);
    return san;
}

std::expected<Move, std::string> parse_san(Position& pos, std::string_view text)
{
    text = trim(text);
    const std::string original(text);

    // Strip annotations / check markers.
    while (!text.empty() && std::string_view("+#!?").find(text.back()) != std::string_view::npos)
        text.remove_suffix(1);

    const MoveList moves = legal_moves(pos);

    if (text == "O-O" || text == "0-0" || text == "O-O-O" || text == "0-0-0")
    {
        const Move::Flag flag = text.size() == 3 ? Move::KingCastle : Move::QueenCastle;
        for (Move m : moves)
            if (m.flag() == flag)
                return m;
        return std::unexpected(std::format("castling '{}' is not legal here", original));
    }

    // Remove decorations that carry no information.
    std::string s;
    for (char c : text)
        if (c != 'x' && c != 'X' && c != ':' && c != '=' && c != '-')
            s += c;

    PieceType pt = Pawn;
    if (!s.empty() && std::string_view("NBRQK").find(s.front()) != std::string_view::npos)
    {
        pt = *piece_from_char(s.front());
        s.erase(0, 1);
    }

    std::optional<PieceType> promo;
    if (pt == Pawn && s.size() >= 3 && is_rank(s[s.size() - 2]))
    {
        if (auto p = piece_from_char(s.back()); p && *p != Pawn && *p != King)
        {
            promo = p;
            s.pop_back();
        }
    }

    if (s.size() < 2 || s.size() > 4)
        return std::unexpected(std::format("cannot parse move '{}'", original));
    const auto to = parse_square(s.substr(s.size() - 2));
    if (!to)
        return std::unexpected(std::format("cannot parse move '{}'", original));

    std::optional<int> from_file;
    std::optional<int> from_rank;
    for (char c : s.substr(0, s.size() - 2))
    {
        if (is_file(c))
            from_file = c - 'a';
        else if (is_rank(c))
            from_rank = c - '1';
        else
            return std::unexpected(std::format("cannot parse move '{}'", original));
    }

    std::optional<Move> found;
    for (Move m : moves)
    {
        if (m.to() != *to || type_of(pos.piece_on(m.from())) != pt || m.is_castle())
            continue;
        if (from_file && file_of(m.from()) != *from_file)
            continue;
        if (from_rank && rank_of(m.from()) != *from_rank)
            continue;
        if (m.is_promotion() != promo.has_value() || (promo && m.promotion_type() != *promo))
            continue;
        if (found)
            return std::unexpected(std::format("ambiguous move '{}'", original));
        found = m;
    }
    if (!found)
        return std::unexpected(std::format("illegal move '{}'", original));
    return *found;
}

std::expected<Move, std::string> parse_move(Position& pos, std::string_view text)
{
    if (auto m = parse_uci(pos, text))
        return m;
    return parse_san(pos, text);
}

} // namespace chess
