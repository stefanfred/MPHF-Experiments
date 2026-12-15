#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include <hash128.hpp>
#include <FingerprintGroupBumping.hpp>

/**
 * Fingerprint threshold bumping: a non-minimal or minimal k-perfect hash function for the heavily loaded regime.
 *
 * Layer l hashes its n_l keys into A_l bins (load gamma * alpha, gamma >= 1 overloads) and gives every key a
 * 32-bit fingerprint. Partial bumping: each bin takes the largest of 2^BITS threshold codes that leaves at most k
 * keys with a smaller fingerprint; the last code keeps all keys, and the other keys are bumped (bins with more than
 * k keys below the first threshold are fully bumped). Full bumping: bins are kept in order of decreasing number of
 * retained keys while the remaining keys fit into the remaining output bins at load <= alpha.
 *
 * Storage, as in fingerprinting: one bit per bin of every layer (concatenated, with rank) marks the kept bins. A
 * kept bin is one output bin, so the answer is the global rank r of the bin, and the threshold codes of all kept
 * bins are stored in rank order (BITS bits at position r * BITS). No per-layer seeds: the hash state is multiplied
 * by an odd constant from layer to layer; bin and fingerprint are the high and low halves of state * A_l.
 *
 * Threshold values (per layer, a table of 2^BITS entries): equal steps of the integral of the square root of the
 * density of the (k+1)-th smallest fingerprint of a bin (Gamma(k+1, mu)), as in ThresholdBasedBumping. Fingerprints
 * below the first threshold always stay, so their query needs no code lookup.
 */
namespace kphf::FingerprintThresholdBumping {

using kphf::FingerprintGroupBumping::MidRank16;

template <int BITS, class Rank = MidRank16>
class FingerprintThresholdBumping {
    static_assert(BITS >= 1 && BITS <= 16);
    static constexpr uint64_t CODES = uint64_t(1) << BITS;
    static constexpr uint64_t KEEP_ALL = CODES - 1;
    static constexpr uint64_t STEP = 0x9E3779B97F4A7C15ULL;

    struct Layer {
        uint64_t A;     // bins of the layer
        uint64_t gOff;  // first bit of the layer in the kept-bin vector
        uint64_t T0;    // first threshold; smaller fingerprints always stay
        uint64_t tab;   // offset of the layer's threshold table
        uint64_t nl;    // keys of the layer; with A, this determines the threshold table
    };
    size_t N = 0, k = 1, M = 0;
    double gamma = 1;
    bool countTables = true;
    std::vector<Layer> layers;
    std::vector<uint64_t> thresholds;  // CODES values per layer, the last one is 2^32 (keep all)
    Rank kept;
    std::vector<uint8_t> codes;  // BITS bits per kept bin, in rank order
    size_t keySteps = 0;

    static void thresholdTable(size_t k, double mu, uint64_t *out) {
        constexpr int S = 4096;
        std::vector<double> F(S + 1, 0);
        for (int i = 1; i <= S; i++) {
            double x = (i - 0.5) / S;  // sqrt of the Gamma(k+1, mu) density, in log space
            double logd = double(k + 1) * std::log(mu) + double(k) * std::log(x) - mu * x - std::lgamma(double(k) + 1);
            F[i] = F[i - 1] + std::exp(0.5 * logd);
        }
        for (uint64_t c = 0; c + 1 < CODES; c++) {
            double target = (double(c) + 0.5) / double(CODES - 1) * F[S];
            int i = int(std::lower_bound(F.begin(), F.end(), target) - F.begin());
            i = std::clamp(i, 1, S);
            double x = (double(i - 1) + (target - F[i - 1]) / std::max(1e-300, F[i] - F[i - 1])) / S;
            out[c] = std::min<uint64_t>(uint64_t(x * 4294967296.0), (1ULL << 32) - 1);
            if (c > 0) out[c] = std::max(out[c], out[c - 1]);
        }
        out[KEEP_ALL] = 1ULL << 32;
    }

    inline uint64_t code(uint64_t r) const {
        uint64_t pos = r * BITS, w;
        std::memcpy(&w, codes.data() + pos / 8, 8);
        return (w >> (pos % 8)) & (CODES - 1);
    }

  public:
    FingerprintThresholdBumping() = default;

    /** @param gamma overloading of each layer (>= 1) */
    FingerprintThresholdBumping(const std::vector<std::string> &keys, size_t k, size_t numBins, double gamma = 1.2)
        : N(keys.size()), k(k), M(numBins), gamma(gamma) {
        std::vector<uint64_t> cur(N);
        for (size_t i = 0; i < N; i++) cur[i] = Hash128(keys[i]).hi * STEP;
        build(cur);
    }

    /**
     * From 64-bit hashes of the keys. With countTables = false, the threshold tables are not counted in count_bits,
     * because they can be recomputed from k and the stored (keys, bins) of each layer.
     */
    FingerprintThresholdBumping(std::span<const uint64_t> hashes, size_t k, size_t numBins, double gamma, bool countTables)
        : N(hashes.size()), k(k), M(numBins), gamma(gamma), countTables(countTables) {
        std::vector<uint64_t> cur(N);
        for (size_t i = 0; i < N; i++) cur[i] = hashes[i] * STEP;
        build(cur);
    }

  private:
    void build(std::vector<uint64_t> &cur) {
        if (uint64_t(N) > uint64_t(k) * M) throw std::invalid_argument("load factor > 1");
        std::vector<uint64_t> next, bits;
        uint64_t R = M, gOff = 0, rank = 0;
        std::vector<uint32_t> cnt, start, fps;
        std::vector<uint64_t> binOf, code;
        std::vector<int64_t> retained;
        std::vector<uint64_t> codeBits;  // packed codes during construction
        int stuck = 0;
        while (!cur.empty()) {
            size_t nl = cur.size();
            keySteps += nl;
            uint64_t A = std::clamp<uint64_t>(uint64_t(std::llround(double(nl) * double(M) / (gamma * double(N)))), 1, R);
            if (stuck >= 8) A = R;  // tiny last layers: overloading can make progress impossible
            Layer L;
            L.A = A, L.gOff = gOff, L.tab = thresholds.size(), L.nl = nl;
            thresholds.resize(thresholds.size() + CODES);
            thresholdTable(k, double(nl) / double(A), thresholds.data() + L.tab);
            const uint64_t *T = thresholds.data() + L.tab;
            L.T0 = T[0];
            // bins and fingerprints, counting sort by bin
            cnt.assign(A, 0);
            binOf.resize(nl);
            for (size_t i = 0; i < nl; i++) cnt[binOf[i] = uint64_t((__uint128_t(cur[i]) * A) >> 64)]++;
            start.assign(A + 1, 0);
            for (uint64_t b = 0; b < A; b++) start[b + 1] = start[b] + cnt[b];
            fps.resize(nl);
            {
                std::vector<uint32_t> pos(start.begin(), start.end() - 1);
                for (size_t i = 0; i < nl; i++) fps[pos[binOf[i]]++] = uint32_t(uint64_t(__uint128_t(cur[i]) * A) >> 32);
            }
            // partial bumping
            retained.assign(A, 0);
            code.assign(A, KEEP_ALL);
            for (uint64_t b = 0; b < A; b++) {
                uint32_t y = cnt[b];
                if (y <= k) { retained[b] = y; continue; }
                uint32_t *s = fps.data() + start[b], *e = s + y;
                std::nth_element(s, s + k, e);
                uint64_t v = s[k];  // (k+1)-th smallest fingerprint
                if (v < T[0]) { retained[b] = -1; continue; }
                uint64_t c = uint64_t(std::upper_bound(T, T + KEEP_ALL, v) - T) - 1;  // largest threshold <= v
                code[b] = c;
                retained[b] = std::count_if(s, e, [&](uint32_t f) { return f < T[c]; });
            }
            // full bumping: keep the fullest bins while the rest fits at load <= alpha
            std::vector<std::vector<uint32_t>> byR(k + 1);
            for (uint64_t b = 0; b < A; b++)
                if (retained[b] >= 0) byR[retained[b]].push_back(uint32_t(b));
            uint64_t S = 0, K = 0, bestK = 0;
            std::vector<uint32_t> order;
            order.reserve(A);
            for (size_t r = k + 1; r-- > 0;)
                for (uint32_t b : byR[r]) {
                    order.push_back(b);
                    S += r, K++;
                    if (__uint128_t(nl - S) * M <= __uint128_t(N) * (R - K)) bestK = K;
                }
            std::vector<bool> keep(A, false);
            for (uint64_t i = 0; i < bestK; i++) keep[order[i]] = true;
            bits.resize((gOff + A) / 64 + 1, 0);
            for (uint64_t b = 0; b < A; b++)
                if (keep[b]) {
                    bits[(gOff + b) / 64] |= 1ULL << ((gOff + b) % 64);
                    uint64_t pos = rank * BITS;
                    if (pos / 64 + 2 > codeBits.size()) codeBits.resize(2 * (pos / 64 + 2), 0);
                    codeBits[pos / 64] |= code[b] << (pos % 64);
                    if (pos % 64 + BITS > 64) codeBits[pos / 64 + 1] |= code[b] >> (64 - pos % 64);
                    rank++;
                }
            layers.push_back(L);
            gOff += A;
            // next layer: keys of bumped bins and keys at or above their bin's threshold
            next.clear();
            for (size_t i = 0; i < nl; i++) {
                uint64_t b = binOf[i];
                bool stays = keep[b] && (uint64_t(__uint128_t(cur[i]) * A) >> 32) < T[code[b]];
                if (!stays) next.push_back(cur[i] * STEP);
            }
            cur.swap(next);
            R -= bestK;
            if (bestK == 0) { if (++stuck > 1000) throw std::runtime_error("FingerprintThresholdBumping: no progress"); }
            else stuck = 0;
            if (!cur.empty() && R == 0) throw std::logic_error("FingerprintThresholdBumping: keys left but no bins");
        }
        codes.assign((rank * BITS + 7) / 8 + 8, 0);  // + 8 bytes for the unaligned 64-bit loads
        std::memcpy(codes.data(), codeBits.data(), std::min(codes.size(), codeBits.size() * 8));
        kept = Rank(bits, gOff);
    }

  public:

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
                if (f < thresholds[L.tab + code(r)]) return r;
            }
            x *= STEP;
        }
        return std::numeric_limits<size_t>::max();  // not a key of the input set
    }

    size_t count_bits() const {
        return 8 * sizeof(*this) + layers.size() * 8 * sizeof(Layer) + kept.bits() + codes.size() * 8
               + (countTables ? thresholds.size() * 32 : 0);  // tables can be recomputed from (k, nl, A)
    }
    size_t numLayers() const { return layers.size(); }
    double averageDepth() const { return N ? double(keySteps) / double(N) : 0; }
};

}  // namespace kphf::FingerprintThresholdBumping
