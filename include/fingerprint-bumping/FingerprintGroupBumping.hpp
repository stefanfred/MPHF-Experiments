#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include <sux/bits/Rank9.hpp>
#include <hash128.hpp>
#include <BiRank.hpp>
#include <MidRank.hpp>

/**
 * Fingerprint group bumping: a non-minimal k-perfect hash function for load factors alpha <= 1.
 *
 * Layer l hashes its n_l keys into B_l bins (load alpha) and cuts the bins into groups of G_l consecutive bins.
 * Every group that contains a bin with more than k keys is bumped. Then the non-overflowing groups with the fewest
 * keys are bumped until the bumped keys fit into the bumped bins at load <= alpha. One bit per group marks the kept
 * groups, and the bumped keys and bins form layer l+1.
 *
 * As in fingerprinting-based perfect hashing, the bits of all layers are concatenated into one rank structure, and
 * no per-layer seeds are needed: the hash state of a key is multiplied by an odd constant from one layer to the
 * next, and the bin is the high half of state * B_l. Query: the first layer whose group is kept answers
 * base_l + G_l * rank(global group) + (bin - G_l * group).
 *
 * Group size: with targetF > 0, G_l is chosen such that a group contains an overflowing bin with probability about
 * targetF (Poisson approximation at the load of the layer). With targetF = 0 ("auto"), each layer tries a few group
 * sizes on the actual bin loads and takes the one with the fewest stored bits per bin that leaves the structure,
 * which minimizes the total space if all layers behave alike.
 */
namespace kphf::FingerprintGroupBumping {

/** Default: 3.3% overhead, at most 4 popcounts and no division (fast for in-cache vectors). */
struct MidRank16 : public inlinerank::MidRank16 {
    using inlinerank::MidRank16::MidRank16;
    static std::string name() { return "MidRank16"; }
};

/** BiRank (Groot Koerkamp): 3.3% overhead, counts inside the cache line (one cache line for large vectors). */
struct BiRank16 : public inlinerank::BiRank16 {
    using inlinerank::BiRank16::BiRank16;
    static std::string name() { return "BiRank16"; }
};

/** sux Rank9 (Vigna), 25% overhead. */
class SuxRank9 {
    std::unique_ptr<std::vector<uint64_t>> words;
    std::unique_ptr<sux::bits::Rank9<>> r;

  public:
    SuxRank9() = default;
    SuxRank9(const std::vector<uint64_t> &bits, size_t n)
        : words(std::make_unique<std::vector<uint64_t>>(bits)),
          r(std::make_unique<sux::bits::Rank9<>>(words->data(), n)) {
    }
    inline bool rankIfSet(size_t i, uint64_t &rk) const {
        if (!(((*words)[i / 64] >> (i % 64)) & 1)) return false;
        rk = r->rank(i);
        return true;
    }
    size_t bits() const { return r->bitCount() - 8 * sizeof(*r) + words->size() * 64; }
    static std::string name() { return "Rank9"; }
};

inline double poissonSurvival(size_t k, double mu) {  // P(Pois(mu) > k), summed in log space
    if (mu <= 0) return 0;
    double lse = -INFINITY;
    size_t up = k + 200 + size_t(40 * std::sqrt(mu + 1) + mu);
    for (size_t m = k + 1; m <= up; m++) {
        double t = -mu + double(m) * std::log(mu) - std::lgamma(double(m) + 1);
        lse = std::max(lse, t) + std::log1p(std::exp(-std::fabs(lse - t)));
    }
    return std::min(1.0, std::exp(lse));
}

template <class Rank = MidRank16>
class FingerprintGroupBumping {
    struct Layer {
        uint64_t B;     // bins
        uint64_t divM;  // ceil(2^64 / G) for G > 1, so j / G = mulhi(divM, j) for j < 2^32
        uint64_t gOff;  // index of the first group of this layer in the bit vector
        int64_t base;   // output = base + G * rank(gOff + group) + (j - G * group)
        uint64_t G;     // group size
    };
    size_t N = 0, k = 1, M = 0;
    double targetF = 0, firstF = 0;
    std::vector<Layer> layers;
    Rank kept;
    size_t keySteps = 0;  // sum of the layer sizes (keys), i.e. N * average query depth

    static constexpr uint64_t STEP = 0x9E3779B97F4A7C15ULL;
    static uint64_t mulhi(uint64_t a, uint64_t b) { return uint64_t((__uint128_t(a) * b) >> 64); }
    static uint64_t groupOf(uint64_t j, const Layer &L) {
        if (L.G == 1) return j;
        return L.B <= (1ULL << 32) ? mulhi(L.divM, j) : j / L.G;
    }

    struct Choice {
        uint64_t G = 1, ng = 0, keptBins = 0, keptGroups = 0;
        std::vector<bool> bumped;
    };

    /** Groups of size G on the bin counts: overflowing groups, then compensation by the lowest groups. */
    Choice evaluate(const std::vector<uint32_t> &cnt, uint64_t G) const {
        uint64_t B = cnt.size();
        Choice c;
        c.G = G;
        c.ng = (B + G - 1) / G;
        std::vector<uint64_t> sum(c.ng, 0);
        c.bumped.assign(c.ng, false);
        for (uint64_t j = 0; j < B; j++) {
            uint64_t g = j / G;
            sum[g] += cnt[j];
            if (cnt[j] > k) c.bumped[g] = true;
        }
        auto bins = [&](uint64_t g) { return g + 1 == c.ng ? B - g * G : G; };
        __uint128_t K = 0, Bb = 0;
        for (uint64_t g = 0; g < c.ng; g++)
            if (c.bumped[g]) K += sum[g], Bb += bins(g);
        auto fits = [&] { return K * M <= __uint128_t(N) * Bb; };  // load of the bumped part <= alpha
        if (!fits()) {
            std::vector<uint32_t> order;
            order.reserve(c.ng);
            for (uint64_t g = 0; g < c.ng; g++)
                if (!c.bumped[g]) order.push_back(uint32_t(g));
            std::sort(order.begin(), order.end(), [&](uint32_t x, uint32_t y) {
                return __uint128_t(sum[x]) * bins(y) < __uint128_t(sum[y]) * bins(x);
            });
            for (uint32_t g : order) {
                if (fits()) break;
                c.bumped[g] = true, K += sum[g], Bb += bins(g);
            }
        }
        c.keptBins = B - uint64_t(Bb);
        for (uint64_t g = 0; g < c.ng; g++) c.keptGroups += !c.bumped[g];
        return c;
    }

    uint64_t groupSizeFor(double f, size_t n, uint64_t B) const {
        double q = poissonSurvival(k, double(n) / double(B));
        if (q <= 0) return B;
        double G = std::log(1 / (1 - f)) / -std::log1p(-q);
        return std::clamp<uint64_t>(uint64_t(std::llround(G)), 1, B);
    }

  public:
    FingerprintGroupBumping() = default;

    /**
     * @param numBins output range M (bins of capacity k)
     * @param targetF probability that a group contains an overflowing bin; 0 chooses the group size per layer
     * @param firstF the same for the first layer (where most queries end); negative: same as targetF
     */
    FingerprintGroupBumping(const std::vector<std::string> &keys, size_t k, size_t numBins, double targetF = 0,
                 double firstF = -1)
        : N(keys.size()), k(k), M(numBins), targetF(targetF), firstF(firstF < 0 ? targetF : firstF) {
        if (uint64_t(N) > uint64_t(k) * M) throw std::invalid_argument("load factor > 1");
        std::vector<uint64_t> cur(N), next, bits;
        for (size_t i = 0; i < N; i++) cur[i] = Hash128(keys[i]).hi * STEP;  // hash state of layer 0
        uint64_t B = M, binOff = 0, gOff = 0, rankOff = 0;
        std::vector<uint32_t> cnt;
        for (size_t l = 0; !cur.empty(); l++) {
            if (l > 100000) throw std::runtime_error("FingerprintGroupBumping: no progress");
            keySteps += cur.size();
            cnt.assign(B, 0);
            for (uint64_t x : cur) cnt[mulhi(x, B)]++;
            Choice best;
            double f0 = l == 0 ? firstF : targetF;
            if (f0 > 0) {
                best = evaluate(cnt, groupSizeFor(f0, cur.size(), B));
            } else {
                double bestCost = INFINITY;  // stored bits per bin that leaves the structure
                uint64_t lastG = 0;
                for (double f : {0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8}) {
                    uint64_t G = groupSizeFor(f, cur.size(), B);
                    if (G == lastG) continue;
                    lastG = G;
                    Choice c = evaluate(cnt, G);
                    double cost = c.keptBins ? double(c.ng) / double(c.keptBins) : INFINITY;
                    if (cost < bestCost || best.bumped.empty()) bestCost = cost, best = std::move(c);
                }
            }
            Layer L;
            L.B = B, L.G = best.G, L.gOff = gOff;
            L.divM = best.G == 1 ? 0 : ~0ULL / best.G + 1;
            L.base = int64_t(binOff) - int64_t(rankOff) * int64_t(best.G);
            bits.resize((gOff + best.ng) / 64 + 1, 0);
            for (uint64_t g = 0; g < best.ng; g++)
                if (!best.bumped[g]) bits[(gOff + g) / 64] |= 1ULL << ((gOff + g) % 64);
            gOff += best.ng, rankOff += best.keptGroups, binOff += best.keptBins;
            layers.push_back(L);
            next.clear();
            for (uint64_t x : cur)
                if (best.bumped[mulhi(x, B) / best.G]) next.push_back(x * STEP);
            cur.swap(next);
            B -= best.keptBins;
            if (!cur.empty() && B == 0) throw std::logic_error("FingerprintGroupBumping: keys left but no bins");
        }
        kept = Rank(bits, gOff);
    }

    size_t operator()(const std::string &key) const { return operator()(Hash128(key).hi); }

    size_t operator()(uint64_t h) const {
        uint64_t x = h * STEP;
        for (const Layer &L : layers) {
            uint64_t j = mulhi(x, L.B);
            uint64_t g = groupOf(j, L);
            uint64_t r;
            if (kept.rankIfSet(L.gOff + g, r)) return uint64_t(L.base + int64_t(r * L.G)) + (j - g * L.G);
            x *= STEP;
        }
        return std::numeric_limits<size_t>::max();  // not a key of the input set
    }

    size_t count_bits() const { return 8 * sizeof(*this) + layers.size() * 8 * sizeof(Layer) + kept.bits(); }
    size_t numLayers() const { return layers.size(); }
    double averageDepth() const { return N ? double(keySteps) / double(N) : 0; }
    uint64_t firstGroupSize() const { return layers.empty() ? 0 : layers[0].G; }
};

}  // namespace kphf::FingerprintGroupBumping
