#include "chess/attacks.hpp"

#include <vector>

namespace chess::attacks
{

namespace detail
{
std::array<Magic, 64> RookMagics;
std::array<Magic, 64> BishopMagics;
std::array<std::array<Bitboard, 64>, 64> BetweenTable;
std::array<std::array<Bitboard, 64>, 64> LineTable;
} // namespace detail

namespace
{

using detail::Magic;

constexpr std::array<std::pair<int, int>, 4> RookDirs = {{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}};
constexpr std::array<std::pair<int, int>, 4> BishopDirs = {{{1, 1}, {1, -1}, {-1, 1}, {-1, -1}}};

constexpr std::size_t RookTableSize = 0x19000;  // 102400
constexpr std::size_t BishopTableSize = 0x1480; // 5248

std::array<Bitboard, RookTableSize> RookTable;
std::array<Bitboard, BishopTableSize> BishopTable;

// Slow ray walk, only used to fill the tables.
Bitboard sliding_attacks(Square s, Bitboard occupied, const std::array<std::pair<int, int>, 4>& dirs)
{
    Bitboard result = 0;
    for (auto [df, dr] : dirs)
    {
        int f = file_of(s) + df;
        int r = rank_of(s) + dr;
        while (f >= 0 && f < 8 && r >= 0 && r < 8)
        {
            const Bitboard b = square_bb(make_square(f, r));
            result |= b;
            if (occupied & b)
                break;
            f += df;
            r += dr;
        }
    }
    return result;
}

// xorshift64* - deterministic, so magic generation is reproducible.
class Prng
{
  public:
    explicit Prng(std::uint64_t seed) : s_(seed) {}

    std::uint64_t next()
    {
        s_ ^= s_ >> 12;
        s_ ^= s_ << 25;
        s_ ^= s_ >> 27;
        return s_ * 2685821657736338717ULL;
    }

    // Few set bits make good magic candidates.
    std::uint64_t sparse() { return next() & next() & next(); }

  private:
    std::uint64_t s_;
};

void init_magics(std::array<Magic, 64>& magics, Bitboard* table, const std::array<std::pair<int, int>, 4>& dirs)
{
    // Seeds known to find magics quickly (taken from Stockfish, per rank).
    constexpr std::array<std::uint64_t, 8> Seeds = {728, 10316, 55013, 32803, 12281, 15100, 16645, 255};

    std::vector<Bitboard> occupancy(4096);
    std::vector<Bitboard> reference(4096);
    std::vector<int> epoch(4096, 0);
    int current_epoch = 0;
    std::size_t offset = 0;

    for (int si = 0; si < 64; ++si)
    {
        const auto s = static_cast<Square>(si);
        Magic& m = magics[si];

        // Board edges are irrelevant for the occupancy unless the piece is on them.
        const Bitboard edges = ((Rank1 | Rank8) & ~rank_bb(rank_of(s))) | ((FileA | FileH) & ~file_bb(file_of(s)));
        m.mask = sliding_attacks(s, 0, dirs) & ~edges;
        const int bits = popcount(m.mask);
        m.shift = static_cast<unsigned>(64 - bits);
        m.attacks = table + offset;

        // Carry-Rippler trick to enumerate all subsets of the mask.
        std::size_t size = 0;
        Bitboard b = 0;
        do
        {
            occupancy[size] = b;
            reference[size] = sliding_attacks(s, b, dirs);
#if defined(CHESS_USE_PEXT)
            m.attacks[_pext_u64(b, m.mask)] = reference[size];
#endif
            ++size;
            b = (b - m.mask) & m.mask;
        } while (b);
        offset += size;

#if !defined(CHESS_USE_PEXT)
        Prng rng(Seeds[static_cast<std::size_t>(rank_of(s))]);
        for (std::size_t i = 0; i < size;)
        {
            do
                m.magic = rng.sparse();
            while (popcount((m.magic * m.mask) >> 56) < 6);

            // Verify that every occupancy maps to an index that is either free or
            // already holds the identical attack set (constructive collision).
            ++current_epoch;
            for (i = 0; i < size; ++i)
            {
                const unsigned idx = m.index(occupancy[i]);
                if (epoch[idx] < current_epoch)
                {
                    epoch[idx] = current_epoch;
                    m.attacks[idx] = reference[i];
                }
                else if (m.attacks[idx] != reference[i])
                {
                    break;
                }
            }
        }
#endif
    }
}

void init_lines()
{
    for (int a = 0; a < 64; ++a)
    {
        for (int b = 0; b < 64; ++b)
        {
            const auto sa = static_cast<Square>(a);
            const auto sb = static_cast<Square>(b);
            detail::BetweenTable[a][b] = 0;
            detail::LineTable[a][b] = 0;
            if (a == b)
                continue;

            for (const auto* dirs : {&RookDirs, &BishopDirs})
            {
                if (sliding_attacks(sa, 0, *dirs) & square_bb(sb))
                {
                    detail::LineTable[a][b] =
                        (sliding_attacks(sa, 0, *dirs) & sliding_attacks(sb, 0, *dirs)) | square_bb(sa) | square_bb(sb);
                    detail::BetweenTable[a][b] =
                        sliding_attacks(sa, square_bb(sb), *dirs) & sliding_attacks(sb, square_bb(sa), *dirs);
                }
            }
        }
    }
}

bool do_init()
{
    init_magics(detail::RookMagics, RookTable.data(), RookDirs);
    init_magics(detail::BishopMagics, BishopTable.data(), BishopDirs);
    init_lines();
    return true;
}

} // namespace

void init()
{
    [[maybe_unused]] static const bool initialised = do_init();
}

} // namespace chess::attacks
