#include "chess/position.hpp"

#include <algorithm>
#include <charconv>
#include <format>
#include <sstream>

namespace chess
{

// ---------------------------------------------------------------------------
// Zobrist keys, generated at compile time with splitmix64 (fixed seed, so
// hashes are stable between runs - handy for opening books / debugging).
// ---------------------------------------------------------------------------
namespace
{

constexpr std::uint64_t splitmix64(std::uint64_t& state)
{
    std::uint64_t z = (state += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

constexpr zobrist::Keys make_keys()
{
    zobrist::Keys k{};
    std::uint64_t state = 0x1234'5678'9ABC'DEF0ULL;
    for (auto& piece : k.piece_square)
        for (auto& key : piece)
            key = splitmix64(state);
    // Castling keys are combined so that castling[rights] is a single lookup.
    std::array<Key, 4> single{};
    for (auto& key : single)
        key = splitmix64(state);
    for (std::size_t rights = 0; rights < 16; ++rights)
    {
        k.castling[rights] = 0;
        for (std::size_t bit = 0; bit < 4; ++bit)
            if (rights & (1u << bit))
                k.castling[rights] ^= single[bit];
    }
    for (auto& key : k.ep_file)
        key = splitmix64(state);
    k.side = splitmix64(state);
    return k;
}

constexpr zobrist::Keys Z = make_keys();

// Castling rights that survive a move touching the given square.
constexpr std::array<CastlingRights, 64> make_castling_mask()
{
    std::array<CastlingRights, 64> m{};
    for (auto& x : m)
        x = AllCastling;
    m[E1] = ~WhiteCastling;
    m[H1] = ~WhiteOO;
    m[A1] = ~WhiteOOO;
    m[E8] = ~BlackCastling;
    m[H8] = ~BlackOO;
    m[A8] = ~BlackOOO;
    return m;
}

constexpr std::array<CastlingRights, 64> CastlingMask = make_castling_mask();

constexpr std::string_view PieceChars = "PNBRQKpnbrqk";

std::string square_name(Square s)
{
    return {static_cast<char>('a' + file_of(s)), static_cast<char>('1' + rank_of(s))};
}

} // namespace

const zobrist::Keys& zobrist::keys() noexcept
{
    return Z;
}

// ---------------------------------------------------------------------------
// Construction / FEN
// ---------------------------------------------------------------------------

Position::Position()
{
    // The start position is always valid.
    *this = *from_fen(StartFen);
}

void Position::clear()
{
    board_.fill(NoPiece);
    by_type_.fill(0);
    by_color_.fill(0);
    side_ = White;
    game_ply_ = 0;
    st_ = State{};
    history_.clear();
}

std::expected<Position, std::string> Position::from_fen(std::string_view fen)
{
    attacks::init();

    Position pos{Empty{}};
    pos.clear();
    pos.history_.reserve(MaxPly * 2);

    std::istringstream in{std::string(fen)};
    std::string board, side, castling = "-", ep = "-";
    int halfmove = 0;
    int fullmove = 1;

    if (!(in >> board >> side))
        return std::unexpected("FEN needs at least a board and a side to move");
    in >> castling >> ep;
    if (!(in >> halfmove))
        halfmove = 0;
    if (!(in >> fullmove))
        fullmove = 1;

    // 1. piece placement, rank 8 first
    int file = 0;
    int rank = 7;
    for (char c : board)
    {
        if (c == '/')
        {
            if (file != 8)
                return std::unexpected(std::format("rank {} does not have 8 squares", rank + 1));
            file = 0;
            if (--rank < 0)
                return std::unexpected("too many ranks");
        }
        else if (c >= '1' && c <= '8')
        {
            file += c - '0';
            if (file > 8)
                return std::unexpected(std::format("rank {} has more than 8 squares", rank + 1));
        }
        else
        {
            const auto idx = PieceChars.find(c);
            if (idx == std::string_view::npos)
                return std::unexpected(std::format("invalid piece character '{}'", c));
            if (file > 7)
                return std::unexpected(std::format("rank {} has more than 8 squares", rank + 1));
            pos.put_piece(static_cast<Piece>(idx), make_square(file, rank));
            ++file;
        }
    }
    if (rank != 0 || file != 8)
        return std::unexpected("board does not describe 64 squares");

    if (popcount(pos.pieces(White, King)) != 1 || popcount(pos.pieces(Black, King)) != 1)
        return std::unexpected("each side needs exactly one king");
    if (pos.pieces(Pawn) & (Rank1 | Rank8))
        return std::unexpected("pawns on the first or last rank");

    // 2. side to move
    if (side == "w")
        pos.side_ = White;
    else if (side == "b")
        pos.side_ = Black;
    else
        return std::unexpected(std::format("invalid side to move '{}'", side));

    // 3. castling rights - silently dropped if king / rook are not in place
    if (castling != "-")
    {
        for (char c : castling)
        {
            switch (c)
            {
            case 'K': pos.st_.castling |= WhiteOO; break;
            case 'Q': pos.st_.castling |= WhiteOOO; break;
            case 'k': pos.st_.castling |= BlackOO; break;
            case 'q': pos.st_.castling |= BlackOOO; break;
            default: return std::unexpected(std::format("invalid castling character '{}'", c));
            }
        }
    }
    auto requires_pieces = [&](CastlingRights cr, Piece king, Square ksq, Piece rook, Square rsq) {
        if ((pos.st_.castling & cr) && (pos.board_[ksq] != king || pos.board_[rsq] != rook))
            pos.st_.castling &= ~cr;
    };
    requires_pieces(WhiteOO, WhiteKing, E1, WhiteRook, H1);
    requires_pieces(WhiteOOO, WhiteKing, E1, WhiteRook, A1);
    requires_pieces(BlackOO, BlackKing, E8, BlackRook, H8);
    requires_pieces(BlackOOO, BlackKing, E8, BlackRook, A8);

    // 4. en passant - only kept if it is actually capturable
    if (ep != "-")
    {
        if (ep.size() != 2 || ep[0] < 'a' || ep[0] > 'h' || (ep[1] != '3' && ep[1] != '6'))
            return std::unexpected(std::format("invalid en passant square '{}'", ep));
        const Square s = make_square(ep[0] - 'a', ep[1] - '1');
        const Color them = ~pos.side_;
        // The square must be on the correct rank, empty, and the pawn that
        // double pushed must be in front of it.
        if (relative_rank(them, rank_of(s)) == 2 && pos.empty(s) && pos.empty(s - pawn_push(them)) &&
            pos.board_[s + pawn_push(them)] == make_piece(them, Pawn))
        {
            pos.side_ = them; // set_ep_if_capturable looks from the mover's side
            pos.set_ep_if_capturable(s);
            pos.side_ = ~them;
        }
    }

    // 5. clocks
    if (halfmove < 0 || fullmove < 1)
        return std::unexpected("invalid move counters");
    pos.st_.halfmove = halfmove;
    pos.st_.plies_from_null = halfmove;
    pos.game_ply_ = 2 * (fullmove - 1) + (pos.side_ == Black ? 1 : 0);

    // The side that just moved must not be in check.
    if (pos.is_attacked(pos.king_square(~pos.side_), pos.side_))
        return std::unexpected("the side not to move is in check");

    pos.st_.checkers = pos.compute_checkers();
    if (popcount(pos.st_.checkers) > 2)
        return std::unexpected("more than two pieces give check");
    pos.st_.key = pos.compute_hash();
    return pos;
}

std::string Position::fen() const
{
    std::string out;
    for (int rank = 7; rank >= 0; --rank)
    {
        int empty_count = 0;
        for (int file = 0; file < 8; ++file)
        {
            const Piece p = board_[make_square(file, rank)];
            if (p == NoPiece)
            {
                ++empty_count;
                continue;
            }
            if (empty_count)
                out += static_cast<char>('0' + empty_count);
            empty_count = 0;
            out += PieceChars[p];
        }
        if (empty_count)
            out += static_cast<char>('0' + empty_count);
        if (rank)
            out += '/';
    }

    out += side_ == White ? " w " : " b ";

    if (st_.castling == NoCastling)
        out += '-';
    if (st_.castling & WhiteOO)
        out += 'K';
    if (st_.castling & WhiteOOO)
        out += 'Q';
    if (st_.castling & BlackOO)
        out += 'k';
    if (st_.castling & BlackOOO)
        out += 'q';

    out += ' ';
    out += st_.ep == NoSquare ? "-" : square_name(st_.ep);
    out += std::format(" {} {}", st_.halfmove, fullmove_number());
    return out;
}

// ---------------------------------------------------------------------------
// Piece bookkeeping
// ---------------------------------------------------------------------------

void Position::put_piece(Piece p, Square s) noexcept
{
    board_[s] = p;
    by_type_[type_of(p)] |= square_bb(s);
    by_color_[color_of(p)] |= square_bb(s);
}

void Position::remove_piece(Square s) noexcept
{
    const Piece p = board_[s];
    by_type_[type_of(p)] ^= square_bb(s);
    by_color_[color_of(p)] ^= square_bb(s);
    board_[s] = NoPiece;
}

void Position::move_piece(Square from, Square to) noexcept
{
    const Piece p = board_[from];
    const Bitboard from_to = square_bb(from) | square_bb(to);
    by_type_[type_of(p)] ^= from_to;
    by_color_[color_of(p)] ^= from_to;
    board_[from] = NoPiece;
    board_[to] = p;
}

Key Position::compute_hash() const noexcept
{
    Key k = 0;
    for (int s = 0; s < 64; ++s)
        if (board_[s] != NoPiece)
            k ^= Z.piece_square[board_[s]][s];
    k ^= Z.castling[st_.castling];
    if (st_.ep != NoSquare)
        k ^= Z.ep_file[file_of(st_.ep)];
    if (side_ == Black)
        k ^= Z.side;
    return k;
}

Bitboard Position::compute_checkers() const noexcept
{
    return attackers_to(king_square(side_)) & pieces(~side_);
}

// Called by the side that just double pushed (side_ is still the mover).
void Position::set_ep_if_capturable(Square ep_square) noexcept
{
    if (attacks::pawn(side_, ep_square) & pieces(~side_, Pawn))
    {
        st_.ep = ep_square;
        st_.key ^= Z.ep_file[file_of(ep_square)];
    }
}

// ---------------------------------------------------------------------------
// Attacks
// ---------------------------------------------------------------------------

Bitboard Position::attackers_to(Square s, Bitboard occupied) const noexcept
{
    return (attacks::pawn(Black, s) & pieces(White, Pawn)) | (attacks::pawn(White, s) & pieces(Black, Pawn)) |
           (attacks::knight(s) & pieces(Knight)) | (attacks::king(s) & pieces(King)) |
           (attacks::bishop(s, occupied) & pieces(Bishop, Queen)) | (attacks::rook(s, occupied) & pieces(Rook, Queen));
}

bool Position::is_attacked(Square s, Color by) const noexcept
{
    const Bitboard them = pieces(by);
    const Bitboard occupied = pieces();
    return (attacks::pawn(~by, s) & pieces(Pawn) & them) || (attacks::knight(s) & pieces(Knight) & them) ||
           (attacks::king(s) & pieces(King) & them) || (attacks::bishop(s, occupied) & pieces(Bishop, Queen) & them) ||
           (attacks::rook(s, occupied) & pieces(Rook, Queen) & them);
}

Bitboard Position::attack_map(Color c) const noexcept
{
    const Bitboard occupied = pieces();
    Bitboard result = c == White ? pawn_attacks_bb<White>(pieces(c, Pawn)) : pawn_attacks_bb<Black>(pieces(c, Pawn));
    Bitboard others = pieces(c) & ~pieces(Pawn);
    while (others)
    {
        const Square s = pop_lsb(others);
        result |= attacks::piece(type_of(board_[s]), s, occupied);
    }
    return result;
}

Bitboard Position::pinned(Color c) const noexcept
{
    const Square ksq = king_square(c);
    const Bitboard them = pieces(~c);
    Bitboard snipers =
        (attacks::rook(ksq, them) & pieces(~c, Rook, Queen)) | (attacks::bishop(ksq, them) & pieces(~c, Bishop, Queen));
    Bitboard result = 0;
    while (snipers)
    {
        const Bitboard blockers = attacks::between(ksq, pop_lsb(snipers)) & pieces(c);
        if (blockers && !more_than_one(blockers))
            result |= blockers;
    }
    return result;
}

PieceType Position::captured_type(Move m) const noexcept
{
    if (m.is_en_passant())
        return Pawn;
    return m.is_capture() ? type_of(board_[m.to()]) : NoPieceType;
}

bool Position::gives_check(Move m)
{
    make_move(m);
    const bool check = in_check();
    unmake_move(m);
    return check;
}

// ---------------------------------------------------------------------------
// Make / unmake
// ---------------------------------------------------------------------------

namespace
{
// Rook from / to squares for a castling move given the king's destination.
constexpr std::pair<Square, Square> castling_rook_squares(Move m) noexcept
{
    const Square to = m.to();
    return m.flag() == Move::KingCastle ? std::pair{to + 1, to - 1} : std::pair{to - 2, to + 1};
}
} // namespace

void Position::make_move(Move m)
{
    history_.push_back(st_);

    const Color us = side_;
    const Color them = ~us;
    const Square from = m.from();
    const Square to = m.to();
    const Piece pc = board_[from];

    st_.key ^= Z.side;
    if (st_.ep != NoSquare)
    {
        st_.key ^= Z.ep_file[file_of(st_.ep)];
        st_.ep = NoSquare;
    }
    ++st_.halfmove;
    ++st_.plies_from_null;
    st_.captured = NoPiece;

    if (m.is_castle())
    {
        const auto [rook_from, rook_to] = castling_rook_squares(m);
        const Piece rook = board_[rook_from];
        move_piece(from, to);
        move_piece(rook_from, rook_to);
        st_.key ^= Z.piece_square[pc][from] ^ Z.piece_square[pc][to] ^ Z.piece_square[rook][rook_from] ^
                   Z.piece_square[rook][rook_to];
    }
    else
    {
        if (m.is_capture())
        {
            const Square cap_sq = m.is_en_passant() ? to - pawn_push(us) : to;
            const Piece captured = board_[cap_sq];
            st_.captured = captured;
            st_.key ^= Z.piece_square[captured][cap_sq];
            st_.halfmove = 0;
            remove_piece(cap_sq);
        }

        move_piece(from, to);
        st_.key ^= Z.piece_square[pc][from] ^ Z.piece_square[pc][to];

        if (type_of(pc) == Pawn)
        {
            st_.halfmove = 0;
            if (m.is_promotion())
            {
                const Piece promoted = make_piece(us, m.promotion_type());
                remove_piece(to);
                put_piece(promoted, to);
                st_.key ^= Z.piece_square[pc][to] ^ Z.piece_square[promoted][to];
            }
            else if (m.flag() == Move::DoublePush)
            {
                set_ep_if_capturable(from + pawn_push(us));
            }
        }
    }

    const CastlingRights lost = ~(CastlingMask[from] & CastlingMask[to]);
    if (st_.castling & lost)
    {
        st_.key ^= Z.castling[st_.castling];
        st_.castling &= ~lost;
        st_.key ^= Z.castling[st_.castling];
    }

    side_ = them;
    ++game_ply_;
    st_.checkers = compute_checkers();
}

void Position::unmake_move(Move m)
{
    side_ = ~side_;
    --game_ply_;

    const Color us = side_;
    const Square from = m.from();
    const Square to = m.to();

    if (m.is_castle())
    {
        const auto [rook_from, rook_to] = castling_rook_squares(m);
        move_piece(to, from);
        move_piece(rook_to, rook_from);
    }
    else
    {
        if (m.is_promotion())
        {
            remove_piece(to);
            put_piece(make_piece(us, Pawn), to);
        }
        move_piece(to, from);
        if (st_.captured != NoPiece)
            put_piece(st_.captured, m.is_en_passant() ? to - pawn_push(us) : to);
    }

    st_ = history_.back();
    history_.pop_back();
}

void Position::make_null_move()
{
    history_.push_back(st_);
    st_.key ^= Z.side;
    if (st_.ep != NoSquare)
    {
        st_.key ^= Z.ep_file[file_of(st_.ep)];
        st_.ep = NoSquare;
    }
    ++st_.halfmove;
    st_.plies_from_null = 0;
    st_.captured = NoPiece;
    side_ = ~side_;
    ++game_ply_;
    st_.checkers = 0; // null moves are never made while in check
}

void Position::unmake_null_move()
{
    side_ = ~side_;
    --game_ply_;
    st_ = history_.back();
    history_.pop_back();
}

// ---------------------------------------------------------------------------
// Draws
// ---------------------------------------------------------------------------

bool Position::is_repetition(int count) const noexcept
{
    const int end = std::min({st_.halfmove, st_.plies_from_null, static_cast<int>(history_.size())});
    int found = 0;
    // Only positions with the same side to move can repeat: step back 2 plies.
    for (int i = 2; i <= end; i += 2)
    {
        if (history_[history_.size() - static_cast<std::size_t>(i)].key == st_.key && ++found >= count)
            return true;
    }
    return false;
}

bool Position::is_insufficient_material() const noexcept
{
    if (pieces(Pawn) | pieces(Rook) | pieces(Queen))
        return false;
    const Bitboard minors = pieces(Knight) | pieces(Bishop);
    if (popcount(minors) <= 1)
        return true;
    // Only bishops, all on the same square colour.
    if (pieces(Knight) == 0)
    {
        const Bitboard bishops = pieces(Bishop);
        return (bishops & LightSquares) == 0 || (bishops & DarkSquares) == 0;
    }
    return false;
}

// ---------------------------------------------------------------------------
// Debug output
// ---------------------------------------------------------------------------

std::string Position::to_string() const
{
    std::string out = "  +---+---+---+---+---+---+---+---+\n";
    for (int rank = 7; rank >= 0; --rank)
    {
        out += static_cast<char>('1' + rank);
        out += " |";
        for (int file = 0; file < 8; ++file)
        {
            const Piece p = board_[make_square(file, rank)];
            out += ' ';
            out += p == NoPiece ? ' ' : PieceChars[p];
            out += " |";
        }
        out += "\n  +---+---+---+---+---+---+---+---+\n";
    }
    out += "    a   b   c   d   e   f   g   h\n";
    out += std::format("FEN: {}\nKey: {:016x}\n", fen(), st_.key);
    return out;
}

std::string to_string(Bitboard b)
{
    std::string out;
    for (int rank = 7; rank >= 0; --rank)
    {
        out += static_cast<char>('1' + rank);
        out += ' ';
        for (int file = 0; file < 8; ++file)
        {
            out += test(b, make_square(file, rank)) ? " X" : " .";
        }
        out += '\n';
    }
    out += "   a b c d e f g h\n";
    return out;
}

std::string to_uci(Move m)
{
    if (m.is_none())
        return "0000";
    std::string out = square_name(m.from()) + square_name(m.to());
    if (m.is_promotion())
        out += "nbrq"[m.promotion_type() - Knight];
    return out;
}

} // namespace chess
