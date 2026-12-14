#pragma once

#include <vector>
#include <cmath>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <algorithm>
#include <span>

#include <hash128.hpp>
#include <bytehamster/util/Function.h>
#include <ThresholdBasedBumping.hpp>
#include <consensus.hpp>

/**
 * k-perfect hash function by partitioned brute-force search (thesis, Section "Partitioned Brute-Force Search").
 *
 * A minimal K-perfect hash function (threshold-based bumping) partitions the n keys into S = ceil(n/K) superbins,
 * K a multiple of k. All superbins except the last one receive exactly K keys (the last one gets the remaining
 * capacity, see ThresholdBasedBumping). The output range has exactly M bins, i.e., load factor alpha = n / (k M).
 *
 * The superbins 0..S-2 get floor or ceil of x = K M / n bins each (about K / (alpha k); x is stored in fixed
 * point, so that queries need no division), and we search a seed that maps their keys to their bins with at most
 * k keys per bin. The seeds are stored with Consensus: a seed that
 * succeeds with probability p gets log2(1/p) + extraBits bits (fractional lengths via fixed-point bit offsets).
 * The last superbin gets the remaining bins and an explicitly stored seed.
 */
namespace kphf::PartitionedBruteForce {

/** Probability that K keys thrown uniformly at random into B bins put at most k keys into every bin. */
inline long double probabilityMaxLoad(uint64_t K, uint64_t B, uint64_t k) {
    if (B == 0) return K == 0 ? 1 : 0;
    if (K > B * k) return 0;
    if (K <= k) return 1;
    std::vector<long double> logFactorial(K + 1);
    for (uint64_t i = 0; i <= K; i++) logFactorial[i] = lgammal((long double) i + 1);
    // h[m]: probability that the bins handled so far have at most k keys each and m keys are left.
    // Bin i receives Binomial(m, 1/(B-i)) of the m remaining keys.
    std::vector<long double> h(K + 1, 0), next(K + 1);
    h[K] = 1;
    for (uint64_t i = 0; i + 1 < B; i++) {
        long double q = 1.0L / (long double) (B - i);
        long double logQ = logl(q), log1Q = log1pl(-q);
        std::fill(next.begin(), next.end(), 0);
        for (uint64_t m = 0; m <= K; m++) {
            if (h[m] == 0) continue;
            for (uint64_t j = 0; j <= std::min(k, m); j++) {
                long double lp = logFactorial[m] - logFactorial[j] - logFactorial[m - j]
                        + (long double) j * logQ + (long double) (m - j) * log1Q;
                next[m - j] += h[m] * expl(lp);
            }
        }
        h.swap(next);
    }
    long double p = 0; // the last bin takes all remaining keys
    for (uint64_t m = 0; m <= std::min(k, K); m++) p += h[m];
    return p;
}

/** log2(1/p): number of seed bits a superbin of K keys with B bins needs. */
inline double seedBits(uint64_t K, uint64_t B, uint64_t k) {
    long double p = probabilityMaxLoad(K, B, k);
    if (p <= 0) return INFINITY;
    return (double) -log2l(p);
}

/** Number of bins that every full superbin gets at least, for n keys and M bins */
inline uint64_t binsPerFullSuperbin(uint64_t K, uint64_t n, uint64_t M) {
    return uint64_t((unsigned __int128) K * M / n);
}

template <uint64_t k, uint64_t K>
class PartitionedBruteForce {
        static_assert(K >= 2 && k >= 1 && K % k == 0);
        static constexpr int outerThresholdSize = std::max(2, int(bytehamster::util::ceillog2(K)));
        using Outer = kphf::ThresholdBasedBumping::ThresholdBasedBumping<K, outerThresholdSize, true>;
        using Consensus = kphf::ThresholdBasedBumpingConsensus::Consensus;
        static constexpr int FIXED_SHIFT = 32;

        Outer outer;
        std::optional<Consensus> consensus;
        uint64_t n = 0, M = 0;
        /** Index of the last superbin; superbins 0..last-1 are full and use consensus */
        uint64_t last = 0;
        uint64_t lastSeed = 0;
        /** Bins per full superbin x = K M / n in 32.32 fixed point (rounded down), so binStart needs no division */
        uint64_t binsFixed = 0;
        /** Bins of a full superbin: binsLo = floor(x) or binsLo + 1 */
        uint64_t binsLo = 0;
        /** Fixed-point seed bits per full superbin with binsLo and binsLo + 1 bins (including extraBits) */
        uint64_t loFixed = 0, hiFixed = 0;
        double costLo = 0;

        static uint64_t mix(Hash128 hash) {
            return bytehamster::util::remix(hash.hi ^ bytehamster::util::remix(hash.lo));
        }

        static uint64_t seed(uint64_t cons, uint64_t value, uint64_t index) {
            return bytehamster::util::remix(cons ^ bytehamster::util::remix(value + 0x9e3779b97f4a7c15ull * index));
        }

        static uint64_t bin(uint64_t hash, uint64_t seed, uint64_t bins) {
            return bytehamster::util::fastrange64(bytehamster::util::remix(hash + seed), bins);
        }

        /**
         * First bin of superbin j, floor(j x'). As K/k <= x' <= x, every full superbin gets at least K/k bins and
         * the bins from binStart(last) to M suffice for the last superbin.
         */
        uint64_t binStart(uint64_t j) const {
            return uint64_t(((unsigned __int128) j * binsFixed) >> FIXED_SHIFT);
        }

        uint64_t bitOffset(uint64_t j) const {
            // Superbins with binsLo+1 bins among the first ones: they need fewer bits each
            uint64_t larger = binStart(j) - j * binsLo;
            unsigned __int128 fixed = (unsigned __int128) j * loFixed
                    - (unsigned __int128) larger * (loFixed - hiFixed);
            return uint64_t(fixed >> FIXED_SHIFT);
        }

        uint64_t length(uint64_t j) const {
            return bitOffset(j + 1) - bitOffset(j);
        }

        /** True if the keys (mixed hashes) fit into the given number of bins with the seed */
        static bool fits(std::span<const uint64_t> keys, uint64_t s, uint64_t bins, std::vector<uint32_t> &counts) {
            counts.assign(bins, 0);
            for (uint64_t hash : keys) {
                if (++counts[bin(hash, s, bins)] > k) {
                    return false;
                }
            }
            return true;
        }

        /** Consensus search over the full superbins 0..last-1 */
        struct Builder {
            const PartitionedBruteForce &parent;
            const std::vector<uint64_t> &hashes; // grouped by superbin, K per superbin
            std::vector<uint32_t> counts;
            uint64_t cur = 0;
            uint64_t backtracks = 0;

            std::optional<uint64_t> search(uint64_t cons, uint64_t from) {
                uint64_t j = cur - 1;
                uint64_t end = uint64_t(1) << parent.length(j);
                uint64_t bins = parent.binStart(j + 1) - parent.binStart(j);
                std::span<const uint64_t> keys(hashes.begin() + j * K, K);
                for (uint64_t value = from; value < end; value++) {
                    if (fits(keys, seed(cons, value, j), bins, counts)) {
                        return value;
                    }
                }
                return {};
            }

            std::optional<uint64_t> advance(uint64_t) {
                if (cur == parent.last) {
                    return {};
                }
                cur++;
                return parent.length(cur - 1);
            }

            uint64_t backtrack() {
                if (++backtracks > 1000 * parent.last + 10000000) {
                    throw std::runtime_error("PartitionedBruteForce: too few seed bits, search does not end");
                }
                cur--;
                return cur == 0 ? 0 : parent.length(cur - 1);
            }

            std::optional<uint64_t> find_first(uint64_t cons) {
                return search(cons, 0);
            }

            std::optional<uint64_t> find_next(uint64_t cons, uint64_t prev) {
                return search(cons, prev + 1);
            }
        };

    public:
        /** Seed bits per superbin above which the construction is considered infeasible (2^bits seeds) */
        static constexpr double MAX_SEED_BITS = 30;

        PartitionedBruteForce() = default;

        /**
         * @param M output range (number of bins), at least ceil(n/k)
         * @param extraBits bits per superbin on top of log2(1/p); small values make the consensus search backtrack more
         * @param overload overload factor of the outer threshold-based bumping function
         */
        PartitionedBruteForce(const std::vector<std::string> &keys, uint64_t M, double extraBits, double overload)
                : n(keys.size()), M(M) {
            if (n == 0 || M * k < n) {
                throw std::invalid_argument("PartitionedBruteForce: no keys or output range too small");
            }
            const uint64_t S = (n + K - 1) / K;
            last = S - 1;
            binsFixed = uint64_t(((unsigned __int128) K * M << FIXED_SHIFT) / n);
            binsLo = binsFixed >> FIXED_SHIFT; // equals floor(K M / n)
            costLo = seedBits(K, binsLo, k);
            double costHi = seedBits(K, binsLo + 1, k);
            if (!(costLo <= MAX_SEED_BITS)) {
                throw std::invalid_argument("PartitionedBruteForce: superbins too large for brute-force search");
            }
            loFixed = uint64_t(std::ldexp(costLo + extraBits, FIXED_SHIFT));
            hiFixed = std::min(loFixed, uint64_t(std::ldexp(costHi + extraBits, FIXED_SHIFT)));

            // Outer function: superbins of exactly K keys, except for the last one
            std::vector<Hash128> hashes;
            hashes.reserve(n);
            for (const std::string &key : keys) {
                hashes.emplace_back(key);
            }
            outer = Outer(hashes, overload);

            // Group the keys by superbin (counting sort)
            std::vector<uint64_t> superbinOf(n);
            std::vector<uint64_t> start(S + 1, 0);
            for (uint64_t i = 0; i < n; i++) {
                superbinOf[i] = outer(hashes[i]);
                if (superbinOf[i] >= S) {
                    throw std::logic_error("PartitionedBruteForce: outer function is not minimal");
                }
                start[superbinOf[i] + 1]++;
            }
            for (uint64_t j = 0; j < last; j++) {
                if (start[j + 1] != K) {
                    throw std::logic_error("PartitionedBruteForce: a superbin other than the last one is not full");
                }
            }
            for (uint64_t j = 0; j < S; j++) {
                start[j + 1] += start[j];
            }
            std::vector<uint64_t> grouped(n);
            for (uint64_t i = 0; i < n; i++) {
                grouped[start[superbinOf[i]]++] = mix(hashes[i]);
            }

            Builder builder{*this, grouped, {}};
            consensus.emplace(builder);

            // Last superbin: remaining bins, plain brute force
            std::span<const uint64_t> lastKeys(grouped.begin() + last * K, grouped.end());
            uint64_t lastBins = M - binStart(last);
            std::vector<uint32_t> counts;
            for (lastSeed = 0; !fits(lastKeys, seed(0, lastSeed, last), lastBins, counts); lastSeed++) {
                if (lastSeed == (uint64_t(1) << 40)) {
                    throw std::runtime_error("PartitionedBruteForce: no seed found for the last superbin");
                }
            }
        }

        uint64_t operator()(const std::string &key) const {
            Hash128 hash(key);
            uint64_t j = outer(hash);
            uint64_t first = binStart(j);
            if (j == last) {
                return first + bin(mix(hash), seed(0, lastSeed, last), M - first);
            }
            auto [cons, value] = consensus->get(bitOffset(j), length(j));
            return first + bin(mix(hash), seed(cons, value, j), binStart(j + 1) - first);
        }

        /** Seed bits of a full superbin with the smaller number of bins, without the extra bits */
        double seedBitsPerSuperbin() const {
            return costLo;
        }

        size_t count_bits() const {
            return sizeof(*this) * 8 - sizeof(outer) * 8 + outer.count_bits()
                    + (consensus ? consensus->count_bits() - sizeof(Consensus) * 8 : 0);
        }
};

} // namespace kphf::PartitionedBruteForce
