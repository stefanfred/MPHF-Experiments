#pragma once
// Rank structures with the counters inlined into the cache lines of the bit vector, so that a rank query touches a
// single cache line of the (large) bit vector.
//  - BiRank16: C++ port of the idea of BiRank (R. Groot Koerkamp, "QuadRank: Engineering a High Throughput Rank",
//    SEA 2026): 512-bit lines with a 16-bit inline counter and 496 payload bits. The counter stores the rank at the
//    middle of the line relative to a 64-bit superblock value (one per 128 lines, separate small array), so at most
//    256 bits need to be popcounted. Space overhead 16/496 = 3.2% (+0.1% superblocks).
//  - BiRank32: 512-bit lines with a 32-bit absolute counter (rank at the middle of the line) and 480 payload bits
//    (6.7% overhead), no superblock array. Supports up to 2^32 ones.
#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

namespace inlinerank {

struct alignas(64) Line {
    uint64_t w[8];
};

struct LineDeleter {
    void operator()(Line *p) const { std::free(p); }
};

inline std::unique_ptr<Line[], LineDeleter> allocLines(size_t n) {
    void *p = std::aligned_alloc(64, std::max<size_t>(1, n) * 64);
    std::memset(p, 0, std::max<size_t>(1, n) * 64);
    return std::unique_ptr<Line[], LineDeleter>(static_cast<Line *>(p));
}

inline bool getBit(const std::vector<uint64_t> &bits, size_t i) { return (bits[i / 64] >> (i % 64)) & 1; }

// m[t] for t in [0,256): suffix mask of the lower half of a line, bits [t, 256); m[256 + t]: prefix mask of the
// upper half, bits [256, 256 + t).
struct Masks {
    alignas(64) uint64_t m[512][4];
    constexpr Masks() : m{} {
        for (unsigned t = 0; t < 256; t++)
            for (unsigned w = 0; w < 4; w++) {
                int lo = int(t) - int(64 * w);
                m[t][w] = lo <= 0 ? ~0ULL : (lo >= 64 ? 0 : (~0ULL << lo));
                m[256 + t][w] = lo >= 64 ? ~0ULL : (lo <= 0 ? 0 : ((1ULL << lo) - 1));
            }
    }
};
inline constexpr Masks maskTable{};

class BiRank16 {
    static constexpr size_t PAY = 496, HDR = 16, MID = 256, LINES_PER_SB = 128;
    size_t numBits = 0, numLines = 0;
    std::unique_ptr<Line[], LineDeleter> lines;
    std::vector<uint64_t> sb;

    static uint64_t popRange(const Line &l, unsigned lo, unsigned hi) {  // popcount of line bits [lo, hi), hi <= 512
        uint64_t c = 0;
        for (unsigned w = 0; w < 8; w++) {
            int a = int(w * 64);
            int s = std::min(64, std::max(0, int(lo) - a)), e = std::min(64, std::max(0, int(hi) - a));
            uint64_t m = (s >= e) ? 0 : ((e == 64 ? ~0ULL : ((1ULL << e) - 1)) & (~0ULL << s));
            c += std::popcount(l.w[w] & m);
        }
        return c;
    }

  public:
    BiRank16() = default;
    BiRank16(const std::vector<uint64_t> &bits, size_t n) : numBits(n) {
        numLines = n / PAY + 1;
        lines = allocLines(numLines);
        sb.assign(numLines / LINES_PER_SB + 1, 0);
        for (size_t i = 0; i < n; i++)
            if (getBit(bits, i)) {
                size_t j = i / PAY, p = HDR + i % PAY;
                lines[j].w[p / 64] |= 1ULL << (p % 64);
            }
        uint64_t rank = 0;
        for (size_t j = 0; j < numLines; j++) {
            if (j % LINES_PER_SB == 0) sb[j / LINES_PER_SB] = rank;
            uint64_t mid = rank + popRange(lines[j], HDR, MID);
            lines[j].w[0] |= (mid - sb[j / LINES_PER_SB]);  // < 128*496 < 2^16
            rank += popRange(lines[j], HDR, 512);
        }
    }
    /** Number of ones in [0, i). */
    inline uint64_t rank(size_t i) const {
        size_t j = i / PAY;
        unsigned p = HDR + unsigned(i - j * PAY);
        const Line &l = lines[j];
        uint64_t base = sb[j / LINES_PER_SB] + (l.w[0] & 0xFFFF);
        unsigned up = p >= MID;  // upper half: count [256, p); lower half: count [p, 256)
        const uint64_t *w = l.w + 4 * up;
        const uint64_t *m = maskTable.m[p];  // lower half: bits [p, 256); upper half: bits [256, p)
        uint64_t c = std::popcount(w[0] & m[0]) + std::popcount(w[1] & m[1]) + std::popcount(w[2] & m[2])
                   + std::popcount(w[3] & m[3]);
        return base + (c ^ (uint64_t(up) - 1)) + (1 - uint64_t(up));
    }
    /** If bit i is set, stores the number of ones in [0, i) in r and returns true. One cache line of the vector. */
    inline bool rankIfSet(size_t i, uint64_t &r) const {
        size_t j = i / PAY;
        unsigned p = HDR + unsigned(i - j * PAY);
        const Line &l = lines[j];
        if (!((l.w[p / 64] >> (p % 64)) & 1)) return false;
        uint64_t base = sb[j / LINES_PER_SB] + (l.w[0] & 0xFFFF);
        unsigned up = p >= MID;
        const uint64_t *w = l.w + 4 * up;
        const uint64_t *m = maskTable.m[p];  // lower half: bits [p, 256); upper half: bits [256, p)
        uint64_t c = std::popcount(w[0] & m[0]) + std::popcount(w[1] & m[1]) + std::popcount(w[2] & m[2])
                   + std::popcount(w[3] & m[3]);
        r = base + (c ^ (uint64_t(up) - 1)) + (1 - uint64_t(up));  // +c or -c, branchless
        return true;
    }
    /** Bit i. */
    inline bool access(size_t i) const {
        size_t j = i / PAY, p = HDR + (i - j * PAY);
        return (lines[j].w[p / 64] >> (p % 64)) & 1;
    }
    inline void prefetch(size_t i) const { __builtin_prefetch(&lines[i / PAY]); }
    size_t bits() const { return numLines * 512 + sb.size() * 64; }
};

class BiRank32 {
    static constexpr size_t PAY = 480, HDR = 32, MID = 256;
    size_t numBits = 0, numLines = 0;
    std::unique_ptr<Line[], LineDeleter> lines;

  public:
    BiRank32() = default;
    BiRank32(const std::vector<uint64_t> &bits, size_t n) : numBits(n) {
        numLines = n / PAY + 1;
        lines = allocLines(numLines);
        for (size_t i = 0; i < n; i++)
            if (getBit(bits, i)) {
                size_t j = i / PAY, p = HDR + i % PAY;
                lines[j].w[p / 64] |= 1ULL << (p % 64);
            }
        uint64_t rank = 0;
        for (size_t j = 0; j < numLines; j++) {
            uint64_t lo = std::popcount(lines[j].w[0]) + std::popcount(lines[j].w[1]) + std::popcount(lines[j].w[2])
                        + std::popcount(lines[j].w[3]);
            uint64_t hi = std::popcount(lines[j].w[4]) + std::popcount(lines[j].w[5]) + std::popcount(lines[j].w[6])
                        + std::popcount(lines[j].w[7]);
            lines[j].w[0] |= (rank + lo);  // rank at line bit 256; must be < 2^32
            rank += lo + hi;
        }
    }
    inline uint64_t rank(size_t i) const {
        size_t j = i / PAY;
        unsigned p = HDR + unsigned(i - j * PAY);
        const Line &l = lines[j];
        uint64_t base = l.w[0] & 0xFFFFFFFFULL;
        unsigned up = p >= MID;
        const uint64_t *w = l.w + 4 * up;
        const uint64_t *m = maskTable.m[p];  // lower half: bits [p, 256); upper half: bits [256, p)
        uint64_t c = std::popcount(w[0] & m[0]) + std::popcount(w[1] & m[1]) + std::popcount(w[2] & m[2])
                   + std::popcount(w[3] & m[3]);
        return base + (c ^ (uint64_t(up) - 1)) + (1 - uint64_t(up));
    }
    inline bool access(size_t i) const {
        size_t j = i / PAY, p = HDR + (i - j * PAY);
        return (lines[j].w[p / 64] >> (p % 64)) & 1;
    }
    inline void prefetch(size_t i) const { __builtin_prefetch(&lines[i / PAY]); }
    size_t bits() const { return numLines * 512; }
};

}  // namespace inlinerank
