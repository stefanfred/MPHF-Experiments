#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <numeric>
#include <stdexcept>
#include <string>
#include <vector>

#include <bytehamster/util/Function.h>
#include <sux/bits/Rank9.hpp>
#include <hash128.hpp>
#include <BiRank.hpp>

/**
 * Group bumping: a non-minimal k-perfect hash function for load factors alpha <= 1.
 *
 * Layer l hashes its n_l keys into B_l bins (load alpha) and cuts the bins into groups of G_l consecutive bins.
 * Every group that contains a bin with more than k keys is bumped. Then the non-overflowing groups with the fewest
 * keys are bumped until the bumped keys fit into the bumped bins at load <= alpha. One bit per group marks the kept
 * groups, and the bumped keys and bins form layer l+1 (with a fresh hash function).
 * Query: the first layer whose group is kept answers offset_l + G_l * rank(group) + (bin mod G_l).
 *
 * Group size: with targetF > 0, G_l is chosen such that a group contains an overflowing bin with probability about
 * targetF (Poisson approximation at the load of the layer). With targetF = 0 ("auto"), each layer tries a few group
 * sizes on the actual bin loads and takes the one with the fewest stored bits per bin that leaves the structure,
 * which minimizes the total space if all layers behave alike.
 */
namespace kphf::GroupBumping {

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
    inline uint64_t rank(size_t i) const { return r->rank(i); }
    inline bool access(size_t i) const { return ((*words)[i / 64] >> (i % 64)) & 1; }
    inline bool rankIfSet(size_t i, uint64_t &rk) const {
        if (!access(i)) return false;
        rk = r->rank(i);
        return true;
    }
    size_t bits() const { return r->bitCount() - 8 * sizeof(*r) + words->size() * 64; }
    static std::string name() { return "Rank9"; }
};

struct BiRank16 : public inlinerank::BiRank16 {
    using inlinerank::BiRank16::BiRank16;
    static std::string name() { return "BiRank16"; }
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

template <class Rank = BiRank16>
class GroupBumping {
    struct Layer {
        uint64_t B = 0;       // bins
        uint64_t G = 1;       // group size
        uint64_t divM = 0;    // ceil(2^64 / G) for division of j < 2^32 by G
        uint64_t offset = 0;  // first output bin of this layer
        Rank kept;            // bit per group: 1 = kept
    };
    size_t N = 0, k = 1, M = 0;
    double targetF = 0;
    std::vector<Layer> layers;
    size_t keySteps = 0;  // sum of the layer sizes (keys), i.e. N * average query depth

    static uint64_t seedOf(size_t l) { return bytehamster::util::remix(l * 0x9E3779B97F4A7C15ULL + 0x632BE59BD9B4E019ULL); }
    static uint64_t binOf(uint64_t h, size_t l, uint64_t B) {
        return bytehamster::util::fastrange64(bytehamster::util::remix(h ^ seedOf(l)), B);
    }
    static uint64_t divide(uint64_t j, const Layer &L) {
        if (L.B <= (1ULL << 32)) return uint64_t((__uint128_t(L.divM) * j) >> 64);
        return j / L.G;
    }

    struct Choice {
        uint64_t G = 1, ng = 0, keptBins = 0;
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
        return c;
    }

    uint64_t groupSizeFor(double f, size_t n, uint64_t B) const {
        double q = poissonSurvival(k, double(n) / double(B));
        if (q <= 0) return B;
        double G = std::log(1 / (1 - f)) / -std::log1p(-q);
        return std::clamp<uint64_t>(uint64_t(std::llround(G)), 1, B);
    }

  public:
    GroupBumping() = default;

    /**
     * @param numBins output range M (bins of capacity k)
     * @param targetF probability that a group contains an overflowing bin; 0 chooses the group size per layer
     */
    GroupBumping(const std::vector<std::string> &keys, size_t k, size_t numBins, double targetF = 0)
        : N(keys.size()), k(k), M(numBins), targetF(targetF) {
        std::vector<uint64_t> cur(N), next;
        for (size_t i = 0; i < N; i++) cur[i] = Hash128(keys[i]).hi;
        if (uint64_t(N) > uint64_t(k) * M) throw std::invalid_argument("load factor > 1");
        uint64_t B = M, offset = 0;
        std::vector<uint32_t> cnt;
        for (size_t l = 0; !cur.empty(); l++) {
            if (l > 100000) throw std::runtime_error("GroupBumping: no progress");
            keySteps += cur.size();
            cnt.assign(B, 0);
            for (uint64_t h : cur) cnt[binOf(h, l, B)]++;
            Choice best;
            if (targetF > 0) {
                best = evaluate(cnt, groupSizeFor(targetF, cur.size(), B));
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
            L.B = B, L.G = best.G, L.offset = offset;
            L.divM = L.G == 1 ? 0 : ~0ULL / L.G + 1;
            std::vector<uint64_t> bits(best.ng / 64 + 1, 0);
            for (uint64_t g = 0; g < best.ng; g++)
                if (!best.bumped[g]) bits[g / 64] |= 1ULL << (g % 64);
            L.kept = Rank(bits, best.ng);
            offset += best.keptBins;
            next.clear();
            for (uint64_t h : cur)
                if (best.bumped[binOf(h, l, B) / best.G]) next.push_back(h);
            cur.swap(next);
            B -= best.keptBins;
            layers.push_back(std::move(L));
            if (!cur.empty() && B == 0) throw std::logic_error("GroupBumping: keys left but no bins");
        }
    }

    size_t operator()(const std::string &key) const { return operator()(Hash128(key).hi); }

    size_t operator()(uint64_t h) const {
        for (size_t l = 0; l < layers.size(); l++) {
            const Layer &L = layers[l];
            uint64_t j = binOf(h, l, L.B);
            uint64_t g = L.G == 1 ? j : divide(j, L);
            uint64_t r;
            if (L.kept.rankIfSet(g, r)) return L.offset + r * L.G + (j - g * L.G);
        }
        return std::numeric_limits<size_t>::max();  // not a key of the input set
    }

    size_t count_bits() const {
        size_t s = 8 * sizeof(*this);
        for (const Layer &L : layers) s += 8 * sizeof(Layer) + L.kept.bits();
        return s;
    }
    size_t numLayers() const { return layers.size(); }
    double averageDepth() const { return N ? double(keySteps) / double(N) : 0; }
    uint64_t firstGroupSize() const { return layers.empty() ? 0 : layers[0].G; }
};

}  // namespace kphf::GroupBumping
