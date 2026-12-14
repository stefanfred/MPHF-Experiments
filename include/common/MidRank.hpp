#pragma once
// Rank on a plain bit vector with 512-bit blocks. Each block stores a 16-bit count of the ones before its middle
// (relative to a 64-bit superblock value per 2^15 bits), so a query popcounts at most 4 words (256 bits) on the side
// of the middle where the position lies, like BiRank (R. Groot Koerkamp, SEA 2026). Unlike BiRank, the counts are
// in a separate array, so block addresses need no division. This is faster for vectors that fit in cache, while
// BiRank needs one cache line less for large vectors. Space overhead 16/512 + 64/32768 = 3.3%.
#include <algorithm>
#include <bit>
#include <cstdint>
#include <vector>
#include "BiRank.hpp"  // mask table

namespace inlinerank {

class MidRank16 {
    std::vector<uint64_t> w;    // bits, padded to whole blocks
    std::vector<uint16_t> mid;  // rank(512 b + 256) - sb[b / 64]
    std::vector<uint64_t> sb;

  public:
    MidRank16() = default;
    MidRank16(const std::vector<uint64_t> &bits, size_t n) {
        size_t blocks = n / 512 + 1;
        w.assign(blocks * 8, 0);
        std::copy(bits.begin(), bits.begin() + std::min(bits.size(), w.size()), w.begin());
        mid.resize(blocks);
        sb.resize(blocks / 64 + 1);
        uint64_t r = 0;
        for (size_t b = 0; b < blocks; b++) {
            if (b % 64 == 0) sb[b / 64] = r;
            uint64_t lo = 0, hi = 0;
            for (int i = 0; i < 4; i++) lo += std::popcount(w[8 * b + i]), hi += std::popcount(w[8 * b + 4 + i]);
            mid[b] = uint16_t(r + lo - sb[b / 64]);  // < 64 * 512
            r += lo + hi;
        }
    }
    /** Number of ones in [0, i). */
    inline uint64_t rank(size_t i) const {
        size_t b = i >> 9;
        unsigned p = unsigned(i & 511), up = p >= 256;
        const uint64_t *x = w.data() + 8 * b + 4 * up;
        const uint64_t *m = maskTable.m[p];  // lower half: bits [p, 256); upper half: bits [256, p)
        uint64_t c = std::popcount(x[0] & m[0]) + std::popcount(x[1] & m[1]) + std::popcount(x[2] & m[2])
                   + std::popcount(x[3] & m[3]);
        return sb[i >> 15] + mid[b] + (c ^ (uint64_t(up) - 1)) + (1 - uint64_t(up));  // +c or -c
    }
    inline bool access(size_t i) const { return (w[i / 64] >> (i % 64)) & 1; }
    /** If bit i is set, stores rank(i) in r and returns true. */
    inline bool rankIfSet(size_t i, uint64_t &r) const {
        if (!access(i)) return false;
        r = rank(i);
        return true;
    }
    size_t bits() const { return w.size() * 64 + mid.size() * 16 + sb.size() * 64; }
};

}  // namespace inlinerank
