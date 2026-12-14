#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

#include <hash128.hpp>
#include <GroupBumping.hpp>

/**
 * Layered threshold bumping: a non-minimal or minimal k-perfect hash function for the heavily loaded regime.
 *
 * Layer l hashes its n_l keys into A_l bins (load gamma * alpha, gamma >= 1 overloads) and gives every key a 32-bit
 * fingerprint. Partial bumping: each bin takes the largest of the thresholds T0, T0 + step, ..., 1 that leaves at
 * most k keys with a smaller fingerprint; the other keys are bumped (bins whose keys below T0 already exceed k
 * become fully bumped). Full bumping: bins are kept in order of decreasing number of retained keys while the
 * remaining keys fit into the remaining output bins at load <= alpha; the other bins are bumped entirely. One bit
 * per bin (concatenated over the layers, with rank) marks the kept bins, and each kept bin stores its threshold
 * index (fixed width per layer). A kept bin is one output bin: the answer is the global rank of the bin.
 * No per-layer seeds: the hash state is multiplied by an odd constant from layer to layer; bin and fingerprint are
 * the high and low halves of state * A_l.
 *
 * Parameters: gamma (overloading), c (T0 such that about k - c sqrt(k) keys of a bin fall below it; c < 0
 * disables thresholds, i.e. plain bin bumping), w (expected keys between two consecutive thresholds).
 */
namespace kphf::ThresholdBumping {

using kphf::GroupBumping::MidRank16;

template <class Rank = MidRank16>
class LayeredThresholdBumping {
    struct Layer {
        uint64_t A;         // bins of the layer
        uint64_t gOff;      // first bit of the layer in the kept-bin vector
        uint64_t rankOff;   // kept bins of the previous layers
        uint64_t thrOff;    // first bit of the layer's threshold indices
        uint64_t T0;        // fingerprints < T0 always stay (2^32: thresholds disabled)
        uint64_t step;      // threshold i is T0 + i * step; index t means "keep all"
        uint32_t width;     // bits per threshold index
    };
    size_t N = 0, k = 1, M = 0;
    double gamma = 1, c = 1, w = 2;
    std::vector<Layer> layers;
    Rank kept;
    std::vector<uint64_t> thr;  // packed threshold indices
    size_t keySteps = 0;

    static constexpr uint64_t STEP = 0x9E3779B97F4A7C15ULL;

    static inline uint64_t getBits(const std::vector<uint64_t> &v, uint64_t pos, uint32_t width) {
        if (width == 0) return 0;
        uint64_t i = pos / 64, o = pos % 64;
        uint64_t x = v[i] >> o;
        if (o + width > 64) x |= v[i + 1] << (64 - o);
        return x & ((width == 64) ? ~0ULL : ((1ULL << width) - 1));
    }
    static inline void setBits(std::vector<uint64_t> &v, uint64_t pos, uint32_t width, uint64_t x) {
        if (width == 0) return;
        if ((pos + width) / 64 + 1 >= v.size()) v.resize((pos + width) / 64 + 2, 0);
        uint64_t i = pos / 64, o = pos % 64;
        v[i] |= x << o;
        if (o + width > 64) v[i + 1] |= x >> (64 - o);
    }

  public:
    LayeredThresholdBumping() = default;

    LayeredThresholdBumping(const std::vector<std::string> &keys, size_t k, size_t numBins, double gamma = 1.1,
                            double c = 1.0, double w = 2.0)
        : N(keys.size()), k(k), M(numBins), gamma(gamma), c(c), w(w) {
        if (uint64_t(N) > uint64_t(k) * M) throw std::invalid_argument("load factor > 1");
        std::vector<uint64_t> cur(N), next, bits;
        for (size_t i = 0; i < N; i++) cur[i] = Hash128(keys[i]).hi * STEP;
        uint64_t R = M, gOff = 0, rankOff = 0, thrOff = 0;
        std::vector<uint32_t> cnt, start, fps;
        std::vector<uint64_t> binOf;
        std::vector<int64_t> retained;
        std::vector<uint64_t> idxOf;
        int stuck = 0;
        while (!cur.empty()) {
            size_t nl = cur.size();
            keySteps += nl;
            uint64_t A = std::clamp<uint64_t>(uint64_t(std::llround(double(nl) * double(M) / (gamma * double(N)))), 1, R);
            if (stuck >= 8) A = R;  // tiny last layers: overloading can make progress impossible
            double mu = double(nl) / double(A);
            // thresholds
            double t0 = c < 0 ? 1.0 : std::clamp((double(k) - c * std::sqrt(double(k))) / mu, 0.0, 1.0);
            Layer L;
            L.A = A, L.gOff = gOff, L.rankOff = rankOff, L.thrOff = thrOff;
            L.T0 = uint64_t(t0 * 4294967296.0);
            uint64_t t = 0;
            if (L.T0 < (1ULL << 32)) {
                t = std::max<uint64_t>(1, uint64_t(std::ceil(mu * (1 - t0) / w)));
                L.step = ((1ULL << 32) - L.T0 + t - 1) / t;  // T0 + t * step >= 2^32
            } else {
                L.step = 0;
            }
            L.width = t == 0 ? 0 : uint32_t(std::bit_width(t));
            // bins and fingerprints, counting sort by bin
            cnt.assign(A, 0);
            binOf.resize(nl);
            for (size_t i = 0; i < nl; i++) {
                __uint128_t p = __uint128_t(cur[i]) * A;
                binOf[i] = uint64_t(p >> 64);
                cnt[binOf[i]]++;
            }
            start.assign(A + 1, 0);
            for (uint64_t b = 0; b < A; b++) start[b + 1] = start[b] + cnt[b];
            fps.resize(nl);
            {
                std::vector<uint32_t> pos(start.begin(), start.end() - 1);
                for (size_t i = 0; i < nl; i++) {
                    __uint128_t p = __uint128_t(cur[i]) * A;
                    fps[pos[binOf[i]]++] = uint32_t(uint64_t(p) >> 32);
                }
            }
            // partial bumping
            retained.assign(A, 0);
            idxOf.assign(A, t);
            for (uint64_t b = 0; b < A; b++) {
                uint32_t y = cnt[b];
                if (y <= k) { retained[b] = y; continue; }
                uint32_t *s = fps.data() + start[b], *e = s + y;
                std::nth_element(s, s + k, e);
                uint64_t v = s[k];  // (k+1)-th smallest fingerprint
                if (v < L.T0) { retained[b] = -1; continue; }
                uint64_t i = (v - L.T0) / L.step;  // largest threshold <= v
                uint64_t T = L.T0 + i * L.step;
                idxOf[b] = i;
                retained[b] = std::count_if(s, e, [&](uint32_t f) { return f < T; });
            }
            // full bumping: keep the fullest bins while the rest fits at load <= alpha
            std::vector<std::vector<uint32_t>> byR(k + 1);
            for (uint64_t b = 0; b < A; b++)
                if (retained[b] >= 0) byR[retained[b]].push_back(uint32_t(b));
            std::vector<bool> keep(A, false);
            uint64_t S = 0, K = 0, bestK = 0;
            auto fits = [&](uint64_t S, uint64_t K) { return __uint128_t(nl - S) * M <= __uint128_t(N) * (R - K); };
            std::vector<uint32_t> order;
            order.reserve(A);
            for (size_t r = k + 1; r-- > 0;)
                for (uint32_t b : byR[r]) {
                    order.push_back(b);
                    S += r, K++;
                    if (fits(S, K)) bestK = K;
                }
            for (uint64_t i = 0; i < bestK; i++) keep[order[i]] = true;
            // store kept bits and threshold indices
            bits.resize((gOff + A) / 64 + 1, 0);
            for (uint64_t b = 0; b < A; b++)
                if (keep[b]) {
                    bits[(gOff + b) / 64] |= 1ULL << ((gOff + b) % 64);
                    setBits(thr, thrOff, L.width, idxOf[b]);
                    thrOff += L.width;
                }
            layers.push_back(L);
            gOff += A, rankOff += bestK;
            // next layer: keys of bumped bins and keys at or above their bin's threshold
            next.clear();
            for (size_t i = 0; i < nl; i++) {
                uint64_t b = binOf[i];
                bool stays = false;
                if (keep[b]) {
                    uint32_t f = uint32_t(uint64_t(__uint128_t(cur[i]) * A) >> 32);
                    uint64_t T = idxOf[b] >= t ? (1ULL << 32) : L.T0 + idxOf[b] * L.step;
                    stays = f < T;
                }
                if (!stays) next.push_back(cur[i] * STEP);
            }
            cur.swap(next);
            R -= bestK;
            if (bestK == 0) { if (++stuck > 1000) throw std::runtime_error("LayeredThresholdBumping: no progress"); }
            else stuck = 0;
            if (!cur.empty() && R == 0) throw std::logic_error("LayeredThresholdBumping: keys left but no bins");
        }
        thr.resize(thrOff / 64 + 2, 0);
        kept = Rank(bits, gOff);
    }

    size_t operator()(const std::string &key) const { return operator()(Hash128(key).hi); }

    size_t operator()(uint64_t h) const {
        uint64_t x = h * STEP;
        for (const Layer &L : layers) {
            __uint128_t p = __uint128_t(x) * L.A;
            uint64_t j = uint64_t(p >> 64);
            uint64_t f = uint64_t(p) >> 32;
            uint64_t r;
            if (kept.rankIfSet(L.gOff + j, r)) {
                if (f < L.T0) return r;  // below the first threshold: always stays
                uint64_t i = getBits(thr, L.thrOff + (r - L.rankOff) * L.width, L.width);
                if (f < L.T0 + i * L.step) return r;  // i = t gives T0 + t * step >= 2^32
            }
            x *= STEP;
        }
        return std::numeric_limits<size_t>::max();  // not a key of the input set
    }

    size_t count_bits() const {
        return 8 * sizeof(*this) + layers.size() * 8 * sizeof(Layer) + kept.bits() + thr.size() * 64;
    }
    size_t numLayers() const { return layers.size(); }
    double averageDepth() const { return N ? double(keySteps) / double(N) : 0; }
};

}  // namespace kphf::ThresholdBumping
