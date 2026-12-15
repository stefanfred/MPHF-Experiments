#pragma once

#include <algorithm>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <type_traits>
#include <vector>

#include <iostream> // needed by consensus/UnalignedBitVector.h
#include <ConsensusRecSplit.h>
#include <ConsensusRecSplitQueryOptimized.h>
#include <bytehamster/util/MurmurHash64.h>
#include <FingerprintThresholdBumping.hpp>

namespace kconsensus {

/**
 * Minimal K-perfect bucketing function for ConsensusRecSplit via fingerprint threshold bumping, without a fallback.
 * The number of keys must be a multiple of K. BITS bits per threshold code: the codes must resolve single keys
 * around the (K+1)-th smallest fingerprint of a bin (standard deviation about sqrt(K) keys), otherwise only few bins
 * are filled exactly per layer.
 */
template <size_t K, int BITS = std::min(16, int(consensus::intLog2(K)) / 2 + 3)>
class FtbBucketing {
        static constexpr double GAMMA = 1.1;
        kphf::FingerprintThresholdBumping::FingerprintThresholdBumping<BITS> ftb;
    public:
        explicit FtbBucketing(std::span<const uint64_t> keys)
                : ftb(keys, K, keys.size() / K, GAMMA, false) {
            if (keys.size() % K != 0) {
                throw std::invalid_argument("FtbBucketing: number of keys must be a multiple of K");
            }
        }

        size_t operator()(uint64_t key) const {
            return ftb(key);
        }

        [[nodiscard]] size_t getBits() const {
            return ftb.count_bits();
        }

        void printBits() const {
            std::cout << "FTB layers: " << ftb.numLayers() << ", average depth: " << ftb.averageDepth() << std::endl;
        }
};

/**
 * Minimal k-perfect hash function: Consensus-RecSplit with splitting trees of the given height, i.e., buckets of
 * bucketSize = k * 2^height keys whose trees stop at tasks of k keys (branch k-perfect-consensus of ConsensusRecSplit).
 *
 * ConsensusRecSplit maps the N mod bucketSize keys that do not fill a whole bucket with its 1-perfect FiPS fallback,
 * at about 3 bits per key. Instead, these keys are split off exactly: they are the keys with the smallest selection
 * hash, below one stored 64-bit threshold. The remaining keys are a multiple of bucketSize, and the split-off keys are
 * handled recursively with a smaller height (see remainderHeight), starting after the bins of the main part. At height 0 (bucketSize = k), the
 * fewer than k remaining keys share the last bin. For k = 1, the recursion stops at bucketSize 4 and leaves the at
 * most 3 remaining keys to the fallback of ConsensusRecSplit.
 */
template <size_t height, double overhead, size_t k, bool queryOptimized, bool ftbBucketing = true>
class KConsensusRecSplit {
    public:
        static constexpr size_t bucketSize = k << height;
    private:
        static_assert(1ul << consensus::intLog2(k) == k, "k must be a power of 2");
        static_assert(k > 1 || height >= 2, "k = 1 needs bucketSize >= 4");
        static constexpr bool isBase = height == 0 || (k == 1 && height <= 2);
        static constexpr bool splitsRemainder = !(k == 1 && isBase);
        static constexpr uint64_t SELECTION_SEED = 0x5bd1e9955bd1e995ull;

        // ConsensusRecSplit's own bucketing function (BumpedKPerfectHashFunction) needs a 1-perfect fallback for the
        // keys that its two layers bump, which is expensive for few buckets. FTB has no fallback but needs a multiple of
        // bucketSize keys, which only the k = 1 base case does not guarantee.
        using bucketing_t = std::conditional_t<ftbBucketing && splitsRemainder,
                FtbBucketing<bucketSize>, consensus::BumpedKPerfectHashFunction<bucketSize>>;
        using tree_t = std::conditional_t<queryOptimized,
                consensus::ConsensusRecSplitQueryOptimized<bucketSize, overhead, k, bucketing_t>,
                consensus::ConsensusRecSplit<bucketSize, overhead, k, bucketing_t>>;
        struct NoRemainder {};
        // Height of the remainder. For large k, the bucketing function alone (height 0) is cheap enough for the few
        // remainder keys and saves the fixed costs of further levels (k = 256, N = 10^7: 0.0220 instead of 0.0223
        // bits per key at heights 7-9), for k = 16 it is too expensive if the remainder is large.
        static constexpr size_t remainderHeight(size_t h) {
            return k == 1 ? std::max<size_t>(h / 2, 2) : (k >= 64 ? 0 : h / 2);
        }
        template <size_t h, bool base> struct RemainderType {
            using type = KConsensusRecSplit<remainderHeight(h), overhead, k, queryOptimized, ftbBucketing>;
        };
        template <size_t h> struct RemainderType<h, true> { using type = NoRemainder; };
        using remainder_t = typename RemainderType<height, isBase>::type;

        size_t mainBins = 0;
        uint64_t threshold = 0; // Keys with a smaller selection hash are split off
        std::unique_ptr<tree_t> main;
        std::unique_ptr<remainder_t> remainder;

        static uint64_t selectionHash(uint64_t key) {
            return bytehamster::util::MurmurHash64Seeded(key, SELECTION_SEED);
        }

    public:
        explicit KConsensusRecSplit(std::span<const std::string> keys) {
            std::vector<uint64_t> hashes;
            hashes.reserve(keys.size());
            for (const std::string &key : keys) {
                hashes.push_back(bytehamster::util::MurmurHash64(key));
            }
            build(hashes);
        }

        explicit KConsensusRecSplit(std::span<const uint64_t> keys) {
            build(keys);
        }

        [[nodiscard]] size_t getBits() const {
            size_t bits = 2 * 64; // mainBins, threshold
            if (main) {
                bits += main->getBits();
            }
            if constexpr (!isBase) {
                if (remainder) {
                    bits += remainder->getBits();
                }
            }
            return bits;
        }

        [[nodiscard]] size_t operator()(const std::string &key) const {
            return operator()(bytehamster::util::MurmurHash64(key));
        }

        [[nodiscard]] size_t operator()(uint64_t key) const {
            if constexpr (splitsRemainder) {
                if (!main || selectionHash(key) < threshold) {
                    if constexpr (isBase) {
                        return mainBins; // Fewer than k keys
                    } else {
                        return mainBins + (*remainder)(key);
                    }
                }
            }
            return (*main)(key);
        }

    private:
        void build(std::span<const uint64_t> keys) {
            std::vector<uint64_t> mainKeys;
            std::vector<uint64_t> remainderKeys;
            size_t numRemainder = splitsRemainder ? keys.size() % bucketSize : 0;
            if (numRemainder == 0) {
                mainKeys.assign(keys.begin(), keys.end());
            } else if (numRemainder == keys.size()) {
                remainderKeys.assign(keys.begin(), keys.end()); // No main part, threshold is not used
            } else {
                std::vector<uint64_t> selection(keys.size());
                for (size_t i = 0; i < keys.size(); i++) {
                    selection[i] = selectionHash(keys[i]);
                }
                std::nth_element(selection.begin(), selection.begin() + numRemainder, selection.end());
                threshold = selection[numRemainder];
                mainKeys.reserve(keys.size() - numRemainder);
                remainderKeys.reserve(numRemainder);
                for (uint64_t key : keys) {
                    (selectionHash(key) < threshold ? remainderKeys : mainKeys).push_back(key);
                }
                if (remainderKeys.size() != numRemainder) {
                    throw std::runtime_error("KConsensusRecSplit: selection hash collision");
                }
            }
            mainBins = (mainKeys.size() + k - 1) / k;
            if (!mainKeys.empty()) {
                main = std::make_unique<tree_t>(std::span<const uint64_t>(mainKeys));
            }
            if constexpr (!isBase) {
                if (!remainderKeys.empty()) {
                    remainder = std::make_unique<remainder_t>(std::span<const uint64_t>(remainderKeys));
                }
            }
        }
};

} // namespace kconsensus
