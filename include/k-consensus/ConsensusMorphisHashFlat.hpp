#pragma once

#include <span>
#include <vector>

#include <ThresholdBasedBumpingConsensus.hpp>
#include "ConsensusMorphisHash.hpp"

namespace kconsensus {

/** Minimal K-perfect bucketing function via threshold-based bumping with consensus */
template <size_t K, int thresholdSize, double overload, double tune>
class TbbcBucketing {
        using Tbbc = kphf::ThresholdBasedBumpingConsensus::ThresholdBasedBumpingConsensus<K, thresholdSize>;
        Tbbc tbbc;

        static Hash128 toHash(uint64_t key) {
            return Hash128(bytehamster::util::remix(key ^ 0x9e3779b97f4a7c15ull), key);
        }

        static std::vector<kphf::ThresholdBasedBumpingConsensus::Key> hashKeys(std::span<const uint64_t> keys) {
            std::vector<Hash128> hashes;
            hashes.reserve(keys.size());
            for (uint64_t key : keys) {
                hashes.push_back(toHash(key));
            }
            return Tbbc::hashKeys(std::span<const Hash128>(hashes), overload);
        }
    public:
        explicit TbbcBucketing(std::span<const uint64_t> keys) : tbbc(hashKeys(keys), overload, tune) {
        }

        size_t operator()(uint64_t key) const {
            return tbbc(toHash(key));
        }

        [[nodiscard]] size_t getBits() const {
            return tbbc.count_bits();
        }
};

/**
 * Flat MorphisHash: threshold-based bumping with consensus maps the keys to buckets of exactly L keys, which are
 * solved with consensus-encoded MorphisHash leaves (see ConsensusMorphisHash with height 0).
 */
template <size_t L, size_t ws, int thresholdSize, double overload, double leafOverhead, bool solTogether,
          double tune = 1.05>
using ConsensusMorphisHashFlat = ConsensusMorphisHash<L, ws, 0, 0.1, leafOverhead, true, solTogether,
        TbbcBucketing<L, thresholdSize, overload, tune>>;

} // namespace kconsensus
