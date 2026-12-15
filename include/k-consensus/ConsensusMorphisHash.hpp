#pragma once

#include <algorithm>
#include <array>
#include <cassert>
#ifdef CMH_TIMING
#include <chrono>
#include <iostream>
#endif
#include <cmath>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include <iostream> // needed by consensus/UnalignedBitVector.h
#include <consensus/UnalignedBitVector.h>
#include <bytehamster/util/MurmurHash64.h>
#include "KConsensusRecSplit.hpp"
#include "MorphisLeaf.hpp"

namespace kconsensus {

/**
 * log2(1/p) for the success probability p of a single MorphisHash seed pair on L keys, as seen by consensus (measured
 * from the fraction of random leaves solved within half the mean seed pair index, then fitted: residuals below 0.08
 * for even L in [12, 64], ws in [1, 5]). For odd L, the two vertex halves overlap by one vertex, which costs about
 * 1.4 bits more.
 */
constexpr double morphisLeafLog2InvP(size_t L, size_t ws) {
    double extraWs = double(ws - 1);
    return 0.4254 * L - 0.397 * std::log2(double(L)) + 1.755 + (L % 2 == 1 ? 1.39 : 0.0)
            + 0.35 * extraWs + 0.0675 * extraWs * extraWs;
}

/**
 * Seed positions of the splitting trees of buckets of L * 2^height keys (L not necessarily a power of 2), in the
 * query-optimized order of consensus::SplittingTreeStorageQueryOptimized: level by level, and the first split of each
 * level gets 0.75 bits more, taken from the root. A split of s keys into halves gets log2(2^s / binom(s, s/2)) +
 * overhead / 3.4 * s^0.75 bits.
 */
template <size_t L, size_t height, double overhead>
class MorphisTreeStorage {
        static constexpr size_t MICRO = 1024 * 1024;
        static constexpr size_t FIRST_BONUS = 750000;

        static constexpr double optimalBitsForSplit(double s) {
            double m = s / 2; // Stirling: log2 binom(2m, m) = 2m - log2(pi m) / 2 - (1 / (8m) - 1 / (192m^3)) / ln 2
            return 0.5 * std::log2(M_PI * m) + (1.0 / (8 * m) - 1.0 / (192 * m * m * m)) / std::log(2.0);
        }

        static constexpr size_t splitMicroBits(size_t level) {
            double s = double(L << (height - level));
            return std::ceil(MICRO * (optimalBitsForSplit(s) + overhead / 3.4 * std::pow(s, 0.75)));
        }

        static constexpr size_t firstSplitMicroBits(size_t level) {
            if (level == 0) {
                return splitMicroBits(0) - std::min(height * FIRST_BONUS, splitMicroBits(0));
            }
            return splitMicroBits(level) + FIRST_BONUS;
        }

        struct Lookup {
            std::array<size_t, height + 1> levelStart{};
            std::array<size_t, height + 1> split{};
            std::array<size_t, height + 1> firstSplit{};
        };

        static constexpr Lookup makeLookup() {
            Lookup lookup;
            for (size_t level = 0; level < height; level++) {
                lookup.split[level] = splitMicroBits(level);
                lookup.firstSplit[level] = firstSplitMicroBits(level);
                lookup.levelStart[level + 1] = lookup.levelStart[level] + lookup.firstSplit[level]
                        + lookup.split[level] * ((1ul << level) - 1);
            }
            return lookup;
        }

        static constexpr Lookup LOOKUP = makeLookup();

    public:
        /** Start of split index of the level in micro bits, index = 2^level is the end of the level */
        static constexpr size_t seedStartMicro(size_t level, size_t index) {
            size_t microBits = LOOKUP.levelStart[level];
            if (index > 0) {
                microBits += LOOKUP.firstSplit[level] + LOOKUP.split[level] * (index - 1);
            }
            return microBits;
        }

        static constexpr size_t totalMicro() {
            return LOOKUP.levelStart[height];
        }
};

/**
 * MPHF for the few keys (fewer than a leaf) that remain after all full buckets: RecSplit-like halving splits down to
 * brute-force bijections of at most 8 keys. The seeds are stored in preorder, counted with Elias-gamma code lengths.
 */
class TinyMphf {
        static constexpr size_t MAX_LEAF = 8;
        size_t numKeys = 0;
        std::vector<uint32_t> seeds;

        static uint64_t hash(uint64_t key, uint64_t seed, size_t m) {
            return bytehamster::util::fastrange64(bytehamster::util::remix(key + seed), m);
        }

        static size_t numNodes(size_t m) {
            return m <= MAX_LEAF ? 1 : 1 + numNodes(m / 2) + numNodes(m - m / 2);
        }

        void build(std::vector<uint64_t> &keys) {
            size_t m = keys.size();
            uint32_t seed = 0;
            if (m <= MAX_LEAF) {
                while (true) {
                    uint64_t taken = 0;
                    bool ok = true;
                    for (uint64_t key : keys) {
                        uint64_t bit = 1ul << hash(key, seed, m);
                        ok &= (taken & bit) == 0;
                        taken |= bit;
                    }
                    if (ok) {
                        break;
                    }
                    seed++;
                }
                seeds.push_back(seed);
                return;
            }
            while (true) {
                size_t numLeft = 0;
                for (uint64_t key : keys) {
                    numLeft += hash(key, seed, m) < m / 2;
                }
                if (numLeft == m / 2) {
                    break;
                }
                seed++;
            }
            seeds.push_back(seed);
            std::vector<uint64_t> left, right;
            for (uint64_t key : keys) {
                (hash(key, seed, m) < m / 2 ? left : right).push_back(key);
            }
            build(left);
            build(right);
        }

    public:
        explicit TinyMphf(std::span<const uint64_t> keys) : numKeys(keys.size()) {
            if (numKeys > 1) {
                std::vector<uint64_t> copy(keys.begin(), keys.end());
                build(copy);
            }
        }

        [[nodiscard]] size_t getBits() const {
            size_t bits = 64;
            for (uint32_t seed : seeds) {
                bits += 2 * std::bit_width(seed + 1ul) - 1;
            }
            return bits;
        }

        [[nodiscard]] size_t operator()(uint64_t key) const {
            size_t m = numKeys, node = 0, offset = 0;
            if (m <= 1) {
                return 0;
            }
            while (m > MAX_LEAF) {
                if (hash(key, seeds[node], m) < m / 2) {
                    node++;
                    m = m / 2;
                } else {
                    node += 1 + numNodes(m / 2);
                    offset += m / 2;
                    m = m - m / 2;
                }
            }
            return offset + hash(key, seeds[node], m);
        }
};

/**
 * MPHF: k-Consensus-RecSplit splitting tree of the given height that stops at leaves of L keys (bucketSize
 * L * 2^height), and MorphisHash in the leaves. The seed pair of each leaf is encoded with consensus, with
 * log2(1/p) + leafOverhead bits for the success probability p of a seed pair (see morphisLeafLog2InvP).
 * integrated: The leaf seeds of a bucket follow its splitting tree (query-optimized order) in the same consensus
 *     bit vector, so a query reads one contiguous region. Otherwise, the leaves are a separate consensus sequence.
 * solTogether: The retrieval solution (L - ws bits) of a leaf directly follows its seed. Otherwise, the solutions
 *     are a separate fixed-width array.
 * Keys beyond the last full bucket are split off with a threshold and handled recursively (height / 2, down to a
 * TinyMphf for fewer than L keys), as in KConsensusRecSplit.
 */
template <size_t L, size_t ws, size_t height, double overhead, double leafOverhead, bool integrated, bool solTogether,
          class Bucketing = FtbBucketing<(L << height)>>
class ConsensusMorphisHash {
    public:
        static constexpr size_t bucketSize = L << height;
    private:
        using Leaf = MorphisLeaf<L, ws>;
        using TreeStorage = MorphisTreeStorage<L, height, overhead>;
        static constexpr size_t W = Leaf::WIDTH;
        static constexpr size_t leavesPerBucket = 1ul << height;
        static constexpr size_t MICRO = 1024 * 1024;
        static constexpr size_t leafMicroBits = std::ceil(MICRO * (morphisLeafLog2InvP(L, ws) + leafOverhead));
        static constexpr size_t leafSolBits = solTogether ? W : 0;
        static constexpr uint64_t SELECTION_SEED = 0x5bd1e9955bd1e995ull;

        // Positions are in micro bits globally, so that no fractional bits are lost at bucket (or, for height 0, leaf)
        // boundaries. A leaf occupies leafMicroBits for its seed, followed by its solution if solTogether.
        static constexpr size_t leafStrideMicro = leafMicroBits + leafSolBits * MICRO;
        static constexpr size_t bucketMicro = TreeStorage::totalMicro() + (integrated ? leavesPerBucket * leafStrideMicro : 0);
        static constexpr size_t leafSeedStart(size_t j) { return j * leafStrideMicro / MICRO; }
        static constexpr size_t leafSeedEnd(size_t j) { return (j * leafStrideMicro + leafMicroBits) / MICRO; }

        template <size_t h, bool base> struct RemainderType {
            using type = ConsensusMorphisHash<L, ws, h / 2, overhead, leafOverhead, integrated, solTogether>;
        };
        template <size_t h> struct RemainderType<h, true> {
            using type = TinyMphf; // Fewer than L keys
        };
        using remainder_t = typename RemainderType<height, height == 0>::type;

        size_t numBuckets = 0;
        uint64_t threshold = 0; // Keys with a smaller selection hash are split off
        std::unique_ptr<Bucketing> bucketing;
        consensus::UnalignedBitVector treeData; // Tree, and leaves if integrated
        consensus::UnalignedBitVector leafData; // Leaves if not integrated
        consensus::UnalignedBitVector solData; // Solutions if not solTogether
        std::unique_ptr<remainder_t> remainder;

        /** Task in consensus order. level == height denotes a leaf. */
        struct Task {
            size_t bucket = 0;
            size_t level = 0;
            size_t index = 0;
            size_t firstLevel = 0;
            size_t lastLevel = 0;

            [[nodiscard]] bool isLeaf() const { return level == height; }
            [[nodiscard]] size_t leaf() const { return bucket * leavesPerBucket + index; }
            [[nodiscard]] bool isFirst() const { return bucket == 0 && level == firstLevel && index == 0; }

            void next() {
                index++;
                if (index == (1ul << level)) {
                    index = 0;
                    level++;
                    if (level > lastLevel) {
                        level = firstLevel;
                        bucket++;
                    }
                }
            }

            void prev() {
                if (index == 0) {
                    if (level == firstLevel) {
                        level = lastLevel;
                        bucket--;
                    } else {
                        level--;
                    }
                    index = (1ul << level) - 1;
                } else {
                    index--;
                }
            }
        };

        /** Bit vector and positions of the seed of a task: (vector, start, end) */
        [[nodiscard]] std::tuple<const consensus::UnalignedBitVector *, size_t, size_t> seedPosition(const Task &t) const {
            size_t base = t.bucket * bucketMicro;
            if (!t.isLeaf()) {
                return {&treeData, (base + TreeStorage::seedStartMicro(t.level, t.index)) / MICRO,
                        (base + TreeStorage::seedStartMicro(t.level, t.index + 1)) / MICRO};
            } else if constexpr (integrated) {
                base += TreeStorage::totalMicro() + t.index * leafStrideMicro;
                return {&treeData, base / MICRO, (base + leafMicroBits) / MICRO};
            } else {
                return {&leafData, leafSeedStart(t.leaf()), leafSeedEnd(t.leaf())};
            }
        }

        [[nodiscard]] std::pair<const consensus::UnalignedBitVector *, size_t> solutionPosition(const Task &t,
                                                                                              size_t seedEnd) const {
            if constexpr (solTogether) {
                return {std::get<0>(seedPosition(t)), seedEnd + W};
            } else {
                return {&solData, (t.leaf() + 1) * W};
            }
        }

        static uint64_t selectionHash(uint64_t key) {
            return bytehamster::util::MurmurHash64Seeded(key, SELECTION_SEED);
        }

        static bool toLeft(uint64_t key, uint64_t seed) {
            return bytehamster::util::remix(key + seed) % 2;
        }

    public:
        explicit ConsensusMorphisHash(std::span<const std::string> keys) {
            std::vector<uint64_t> hashes;
            hashes.reserve(keys.size());
            for (const std::string &key : keys) {
                hashes.push_back(bytehamster::util::MurmurHash64(key));
            }
            build(hashes);
        }

        explicit ConsensusMorphisHash(std::span<const uint64_t> keys) {
            build(keys);
        }

        [[nodiscard]] size_t getBits() const {
            size_t bits = 2 * 64; // numBuckets, threshold
            if (bucketing) {
                bits += bucketing->getBits() + treeData.bitSize() + leafData.bitSize() + solData.bitSize();
            }
            if (remainder) {
                bits += remainder->getBits();
            }
            return bits;
        }

        [[nodiscard]] size_t operator()(const std::string &key) const {
            return operator()(bytehamster::util::MurmurHash64(key));
        }

        [[nodiscard]] size_t operator()(uint64_t key) const {
            if (numBuckets == 0 || selectionHash(key) < threshold) {
                return numBuckets * bucketSize + (*remainder)(key);
            }
            Task t;
            t.bucket = (*bucketing)(key);
            for (; t.level < height; t.level++) {
                auto [vec, start, end] = seedPosition(t);
                t.index = 2 * t.index + !toLeft(key, vec->readAt(end));
            }
            auto [vec, start, end] = seedPosition(t);
            size_t width = end - start;
            uint64_t seed = vec->readAt(end);
            auto [solVec, solEnd] = solutionPosition(t, end);
            uint64_t solution = solVec->readAt(solEnd) & Leaf::SOLUTION_MASK;
            uint64_t z = seed & ((1ul << width) - 1);
            return t.leaf() * L + Leaf::eval(Leaf::salted(key, seed >> width), z, solution);
        }

    private:
        void build(std::span<const uint64_t> keys) {
            std::vector<uint64_t> mainKeys;
            std::vector<uint64_t> remainderKeys;
            size_t numRemainder = keys.size() % bucketSize;
            if (numRemainder == 0) {
                mainKeys.assign(keys.begin(), keys.end());
            } else if (numRemainder == keys.size()) {
                remainderKeys.assign(keys.begin(), keys.end());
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
                    throw std::runtime_error("ConsensusMorphisHash: selection hash collision");
                }
            }
            if (!remainderKeys.empty()) {
                remainder = std::make_unique<remainder_t>(std::span<const uint64_t>(remainderKeys));
            }
            if (mainKeys.empty()) {
                return;
            }
            numBuckets = mainKeys.size() / bucketSize;
            bucketing = std::make_unique<Bucketing>(std::span<const uint64_t>(mainKeys));

            // Sort keys by bucket
            std::vector<uint64_t> sorted(mainKeys.size());
            std::vector<size_t> counters(numBuckets);
            for (uint64_t key : mainKeys) {
                size_t bucket = (*bucketing)(key);
                sorted.at(bucket * bucketSize + counters.at(bucket)++) = key;
            }
            mainKeys.clear();
            mainKeys.shrink_to_fit();

            treeData.clearAndResize((numBuckets * bucketMicro + MICRO - 1) / MICRO);
            if constexpr (!integrated) {
                leafData.clearAndResize(leafSeedStart(numBuckets * leavesPerBucket));
            }
            if constexpr (!solTogether) {
                solData.clearAndResize(numBuckets * leavesPerBucket * W);
            }
            if constexpr (integrated) {
                search(sorted, 0, height);
            } else {
#ifdef CMH_TIMING
                auto t0 = std::chrono::steady_clock::now();
#endif
                if constexpr (height > 0) {
                    search(sorted, 0, height - 1);
                }
#ifdef CMH_TIMING
                auto t1 = std::chrono::steady_clock::now();
#endif
                search(sorted, height, height);
#ifdef CMH_TIMING
                auto t2 = std::chrono::steady_clock::now();
                std::cout << "TIMING tree " << std::chrono::duration<double, std::nano>(t1 - t0).count() / sorted.size()
                          << " leaves " << std::chrono::duration<double, std::nano>(t2 - t1).count() / sorted.size()
                          << " ns/key" << std::endl;
#endif
            }
        }

        /** Consensus search over the tasks with levels in [firstLevel, lastLevel] of all buckets */
        void search(std::vector<uint64_t> &keys, size_t firstLevel, size_t lastLevel) {
            for (uint64_t rootSeed = 0; ; rootSeed++) {
                Task t;
                t.level = t.firstLevel = firstLevel;
                t.lastLevel = lastLevel;
                auto [vec, start, end] = seedPosition(t);
                const_cast<consensus::UnalignedBitVector *>(vec)->writeRootSeed(rootSeed);
                if (searchFrom(keys, t)) {
                    return;
                }
            }
        }

        bool searchFrom(std::vector<uint64_t> &keys, Task t) {
            std::array<std::pair<size_t, std::unique_ptr<typename Leaf::Solver>>, 4> solvers;
            auto [firstVec, firstStart, firstEnd] = seedPosition(t);
            uint64_t seed = firstVec->readAt(firstEnd);
            while (true) {
                auto [cvec, start, end] = seedPosition(t);
                auto *vec = const_cast<consensus::UnalignedBitVector *>(cvec);
                uint64_t mask = (1ul << (end - start)) - 1;
                bool success = false;
                if (t.isLeaf()) {
                    // Backtracking retries recent leaves with the same salt, which continues their search
                    uint64_t salt = seed >> (end - start);
                    auto &[cachedLeaf, solver] = solvers[t.leaf() % solvers.size()];
                    if (!solver || cachedLeaf != t.leaf() || solver->salt != salt) {
                        cachedLeaf = t.leaf();
                        solver = std::make_unique<typename Leaf::Solver>(
                                std::span<const uint64_t>(keys.data() + t.leaf() * L, L), salt);
                    }
                    auto result = solver->solve(seed & mask, mask);
                    if (result) {
                        seed = (seed & ~mask) | result->z;
                        auto [csolVec, solEnd] = solutionPosition(t, end);
                        auto *solVec = const_cast<consensus::UnalignedBitVector *>(csolVec);
                        vec->writeTo(end, seed);
                        uint64_t v = solVec->readAt(solEnd);
                        solVec->writeTo(solEnd, (v & ~Leaf::SOLUTION_MASK) | result->solution);
                        success = true;
                    }
                } else {
                    size_t taskSize = bucketSize >> t.level;
                    std::span<uint64_t> taskKeys(keys.data() + t.bucket * bucketSize + t.index * taskSize, taskSize);
                    for (uint64_t maxSeed = seed | mask; ; seed++) {
                        size_t numToLeft = 0;
                        for (uint64_t key : taskKeys) {
                            numToLeft += toLeft(key, seed);
                        }
                        if (numToLeft == taskSize / 2) {
                            success = true;
                            break;
                        }
                        if (seed == maxSeed) {
                            break;
                        }
                    }
                    if (success) {
                        std::partition(taskKeys.begin(), taskKeys.end(), [&](uint64_t key) { return toLeft(key, seed); });
                        vec->writeTo(end, seed);
                    }
                }
                if (success) {
                    t.next();
                    if (t.bucket == numBuckets) {
                        return true;
                    }
                    auto [nvec, nstart, nend] = seedPosition(t);
                    seed = nvec->readAt(nend);
                } else {
                    // Backtrack, resetting all tasks that are at their maximum seed
                    while (true) {
                        auto [bvec, bstart, bend] = seedPosition(t);
                        uint64_t bmask = (1ul << (bend - bstart)) - 1;
                        seed = bvec->readAt(bend) & ~bmask;
                        const_cast<consensus::UnalignedBitVector *>(bvec)->writeTo(bend, seed);
                        if (t.isFirst()) {
                            return false;
                        }
                        t.prev();
                        auto [pvec, pstart, pend] = seedPosition(t);
                        seed = pvec->readAt(pend);
                        uint64_t pmask = (1ul << (pend - pstart)) - 1;
                        if ((seed & pmask) != pmask) {
                            seed++;
                            break;
                        }
                    }
                }
            }
        }
};

} // namespace kconsensus
