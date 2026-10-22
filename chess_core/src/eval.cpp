#include "chess/eval.hpp"

#include <array>

namespace chess
{

namespace
{

using Table = std::array<int, 64>;

// Tables are written from white's point of view with rank 8 in the first row,
// i.e. index 0 = a8. A white piece on square s uses table[s ^ 56], a black
// piece uses table[s] (vertical mirror).
// clang-format off
constexpr Table PawnTable = {
     0,  0,  0,  0,  0,  0,  0,  0,
    50, 50, 50, 50, 50, 50, 50, 50,
    10, 10, 20, 30, 30, 20, 10, 10,
     5,  5, 10, 25, 25, 10,  5,  5,
     0,  0,  0, 20, 20,  0,  0,  0,
     5, -5,-10,  0,  0,-10, -5,  5,
     5, 10, 10,-20,-20, 10, 10,  5,
     0,  0,  0,  0,  0,  0,  0,  0,
};

constexpr Table PawnEndgameTable = {
     0,  0,  0,  0,  0,  0,  0,  0,
    80, 80, 80, 80, 80, 80, 80, 80,
    50, 50, 50, 50, 50, 50, 50, 50,
    30, 30, 30, 30, 30, 30, 30, 30,
    20, 20, 20, 20, 20, 20, 20, 20,
    10, 10, 10, 10, 10, 10, 10, 10,
     0,  0,  0,  0,  0,  0,  0,  0,
     0,  0,  0,  0,  0,  0,  0,  0,
};

constexpr Table KnightTable = {
   -50,-40,-30,-30,-30,-30,-40,-50,
   -40,-20,  0,  0,  0,  0,-20,-40,
   -30,  0, 10, 15, 15, 10,  0,-30,
   -30,  5, 15, 20, 20, 15,  5,-30,
   -30,  0, 15, 20, 20, 15,  0,-30,
   -30,  5, 10, 15, 15, 10,  5,-30,
   -40,-20,  0,  5,  5,  0,-20,-40,
   -50,-40,-30,-30,-30,-30,-40,-50,
};

constexpr Table BishopTable = {
   -20,-10,-10,-10,-10,-10,-10,-20,
   -10,  0,  0,  0,  0,  0,  0,-10,
   -10,  0,  5, 10, 10,  5,  0,-10,
   -10,  5,  5, 10, 10,  5,  5,-10,
   -10,  0, 10, 10, 10, 10,  0,-10,
   -10, 10, 10, 10, 10, 10, 10,-10,
   -10,  5,  0,  0,  0,  0,  5,-10,
   -20,-10,-10,-10,-10,-10,-10,-20,
};

constexpr Table RookTable = {
     0,  0,  0,  0,  0,  0,  0,  0,
     5, 10, 10, 10, 10, 10, 10,  5,
    -5,  0,  0,  0,  0,  0,  0, -5,
    -5,  0,  0,  0,  0,  0,  0, -5,
    -5,  0,  0,  0,  0,  0,  0, -5,
    -5,  0,  0,  0,  0,  0,  0, -5,
    -5,  0,  0,  0,  0,  0,  0, -5,
     0,  0,  0,  5,  5,  0,  0,  0,
};

constexpr Table QueenTable = {
   -20,-10,-10, -5, -5,-10,-10,-20,
   -10,  0,  0,  0,  0,  0,  0,-10,
   -10,  0,  5,  5,  5,  5,  0,-10,
    -5,  0,  5,  5,  5,  5,  0, -5,
     0,  0,  5,  5,  5,  5,  0, -5,
   -10,  5,  5,  5,  5,  5,  0,-10,
   -10,  0,  5,  0,  0,  0,  0,-10,
   -20,-10,-10, -5, -5,-10,-10,-20,
};

constexpr Table KingMiddlegameTable = {
   -30,-40,-40,-50,-50,-40,-40,-30,
   -30,-40,-40,-50,-50,-40,-40,-30,
   -30,-40,-40,-50,-50,-40,-40,-30,
   -30,-40,-40,-50,-50,-40,-40,-30,
   -20,-30,-30,-40,-40,-30,-30,-20,
   -10,-20,-20,-20,-20,-20,-20,-10,
    20, 20,  0,  0,  0,  0, 20, 20,
    20, 30, 10,  0,  0, 10, 30, 20,
};

constexpr Table KingEndgameTable = {
   -50,-40,-30,-20,-20,-30,-40,-50,
   -30,-20,-10,  0,  0,-10,-20,-30,
   -30,-10, 20, 30, 30, 20,-10,-30,
   -30,-10, 30, 40, 40, 30,-10,-30,
   -30,-10, 30, 40, 40, 30,-10,-30,
   -30,-10, 20, 30, 30, 20,-10,-30,
   -30,-30,  0,  0,  0,  0,-30,-30,
   -50,-30,-30,-30,-30,-30,-30,-50,
};
// clang-format on

// Middlegame / endgame tables per piece type.
constexpr std::array<const Table*, 6> Middlegame = {&PawnTable, &KnightTable, &BishopTable,
                                                    &RookTable, &QueenTable,  &KingMiddlegameTable};
constexpr std::array<const Table*, 6> Endgame = {&PawnEndgameTable, &KnightTable, &BishopTable,
                                                 &RookTable,        &QueenTable,  &KingEndgameTable};

constexpr int PhaseWeight[6] = {0, 1, 1, 2, 4, 0};
constexpr int MaxPhase = 24;

// Bonus for passed pawns by relative rank (only applied in addition to the tables).
constexpr int PassedBonus[8] = {0, 5, 10, 20, 35, 60, 100, 0};

constexpr int BishopPairBonus = 30;
constexpr int Tempo = 10;

constexpr std::array<std::array<Bitboard, 64>, 2> make_passed_masks()
{
    std::array<std::array<Bitboard, 64>, 2> masks{};
    for (int s = 0; s < 64; ++s)
    {
        const int f = s & 7;
        const int r = s >> 3;
        Bitboard files = file_bb(f);
        if (f > 0)
            files |= file_bb(f - 1);
        if (f < 7)
            files |= file_bb(f + 1);
        Bitboard ahead_white = 0;
        Bitboard ahead_black = 0;
        for (int rr = r + 1; rr < 8; ++rr)
            ahead_white |= rank_bb(rr);
        for (int rr = r - 1; rr >= 0; --rr)
            ahead_black |= rank_bb(rr);
        masks[White][s] = files & ahead_white;
        masks[Black][s] = files & ahead_black;
    }
    return masks;
}

constexpr auto PassedMask = make_passed_masks();

} // namespace

int evaluate(const Position& pos)
{
    int mg[2] = {0, 0};
    int eg[2] = {0, 0};
    int phase = 0;

    for (Color c : {White, Black})
    {
        for (int pt = Pawn; pt <= King; ++pt)
        {
            Bitboard b = pos.pieces(c, static_cast<PieceType>(pt));
            while (b)
            {
                const Square s = pop_lsb(b);
                const int idx = c == White ? (s ^ 56) : s;
                mg[c] += PieceValue[pt] + (*Middlegame[pt])[idx];
                eg[c] += PieceValue[pt] + (*Endgame[pt])[idx];
                phase += PhaseWeight[pt];

                if (pt == Pawn && !(PassedMask[c][s] & pos.pieces(~c, Pawn)))
                {
                    const int bonus = PassedBonus[relative_rank(c, rank_of(s))];
                    mg[c] += bonus / 2;
                    eg[c] += bonus;
                }
            }
        }
        if (more_than_one(pos.pieces(c, Bishop)))
        {
            mg[c] += BishopPairBonus;
            eg[c] += BishopPairBonus;
        }
    }

    phase = std::min(phase, MaxPhase);
    const int mg_score = mg[White] - mg[Black];
    const int eg_score = eg[White] - eg[Black];
    const int score = (mg_score * phase + eg_score * (MaxPhase - phase)) / MaxPhase;

    return (pos.side_to_move() == White ? score : -score) + Tempo;
}

} // namespace chess
