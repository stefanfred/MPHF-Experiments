#pragma once

#include <array>
#include <bitset>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include <bytehamster/util/Function.h>
#include <MorphisHash-internal.h>

namespace kconsensus {

/**
 * MorphisHash base case (bipartite ShockHash with a retrieval of WIDTH = L - ws bits for the orientation) on exactly
 * L keys, with the seed pair searched in a bounded range so that it can be encoded with consensus.
 * The seed pair is the triangular index z of two candidate seeds of the QuadSplit candidate finder, i.e., z enumerates
 * the pairs in the same order as MorphisHash. Consensus gives each leaf a fixed number of bits for z and uses the
 * preceding bits as salt that rehashes the keys of the leaf.
 */
template <size_t L, size_t ws>
struct MorphisLeaf {
    static_assert(L >= morphishash::SockHash2SeedFinderLeafSizeThreshold, "Leaves use the QuadSplit candidate finder");
    static_assert(L <= 64 && ws >= 1 && ws < L, "The retrieval solution must fit into 63 bits");
    static constexpr size_t WIDTH = L - ws;
    static constexpr uint64_t SOLUTION_MASK = (1ul << WIDTH) - 1;
    using Finder = morphishash::QuadSplitCandidateFinderList<L, true>;
    using Cache = morphishash::SeedCache<L, true>;

    struct Result {
        uint64_t z;
        uint64_t solution;
    };

    static uint64_t salted(uint64_t key, uint64_t salt) {
        return bytehamster::util::remix(key + salt);
    }

    /** Position in [0, L) of a key that was salted with the salt of its leaf */
    static size_t eval(uint64_t saltedKey, uint64_t z, uint64_t solution) {
        uint64_t retrieved = __builtin_parityll(solution & morphishash::sh2remix64(saltedKey ^ z));
        return morphishash::queryHash(z, saltedKey, retrieved, L);
    }

    /**
     * Search state for the keys of one leaf with one salt. Seed pairs are enumerated in increasing order of z, so a
     * search for z >= z0 can continue where the previous search of the same leaf stopped (consensus backtracking
     * retries a leaf with the same salt and the next larger z).
     */
    class Solver {
            Finder finder;
            std::vector<Cache> candidates;
            Cache current;    // Candidate whose pairs with candidates[0, other) were not all tested yet
            Cache shifted;    // current, shifted to the second vertex half
            size_t other = 0;
            bool hasCurrent = false;
            uint64_t lastZ = 0; // All pairs with z < lastZ are done
            morphishash::CuckooUnionFind unionFind{L};

        public:
            const uint64_t salt;

            Solver(std::span<const uint64_t> keys, uint64_t salt) : finder(saltKeys(keys, salt)), salt(salt) {
            }

            /** Smallest working seed pair z in [z0, zMax] */
            std::optional<Result> solve(uint64_t z0, uint64_t zMax) {
                if (z0 < lastZ) { // Cannot go back, start from scratch
                    finder = Finder(std::vector<uint64_t>(finder.keys.begin(), finder.keys.end()));
                    candidates.clear();
                    hasCurrent = false;
                }
                lastZ = z0;
                while (true) {
                    if (!hasCurrent) {
                        current = finder.next();
                        other = 0;
                        hasCurrent = true;
                        shifted = current;
                        for (size_t i = 0; i < L; i++) {
                            shifted.hashes[i] += L / 2;
                        }
                    }
                    uint64_t seed1 = current.seed; // Candidates come in increasing order
                    if (seed1 > 0 && morphishash::pairTriangular(seed1, 0) > zMax) {
                        return {};
                    }
                    for (; other < candidates.size(); other++) {
                        const Cache &o = candidates[other];
                        uint64_t z = morphishash::pairTriangular(seed1, o.seed);
                        if (z < z0) {
                            continue;
                        } else if (z > zMax) {
                            return {};
                        }
                        lastZ = z + 1;
                        if ((o.isolatedVertices & current.isolatedVertices) != 0) {
                            continue;
                        }
                        unionFind.clear();
                        size_t li = 0;
                        for (; li < L; li++) {
                            if (!unionFind.unionIsStillPseudoforest(shifted.hashes[li], o.hashes[li])) {
                                break;
                            }
                        }
                        if (li != L || !morphishash::isFloatAccurateTriangular(seed1, o.seed)) {
                            continue;
                        }
                        std::optional<uint64_t> solution = solveRetrieval(finder.keys, z, shifted, o);
                        if (solution) {
                            other++;
                            return Result{z, *solution};
                        }
                    }
                    candidates.push_back(current);
                    hasCurrent = false;
                }
            }
    };

    /** Smallest working seed pair z in [z0, zMax] for the salted keys */
    static std::optional<Result> solve(std::span<const uint64_t> keys, uint64_t salt, uint64_t z0, uint64_t zMax) {
        return Solver(keys, salt).solve(z0, zMax);
    }

private:
    static std::vector<uint64_t> saltKeys(std::span<const uint64_t> keys, uint64_t salt) {
        assert(keys.size() == L);
        std::vector<uint64_t> saltedKeys(L);
        for (size_t i = 0; i < L; i++) {
            saltedKeys[i] = salted(keys[i], salt);
        }
        return saltedKeys;
    }

    /** Gaussian elimination as in MorphisHash: one equation per vertex, the parity selects the orientation */
    static std::optional<uint64_t> solveRetrieval(const std::array<uint64_t, L> &keys, uint64_t z,
                                                  const Cache &shifted, const Cache &other) {
        std::array<uint64_t, L> matrix{};
        std::bitset<L> rhs;
        rhs.set();
        for (size_t i = 0; i < L; i++) {
            uint64_t row = morphishash::sh2remix64(keys[i] ^ z) & SOLUTION_MASK;
            matrix[shifted.hashes[i]] ^= row;
            rhs[shifted.hashes[i]].flip();
            matrix[other.hashes[i]] ^= row;
        }
        std::bitset<L> usedRow;
        for (size_t column = 0; column < WIDTH; column++) {
            size_t pivot = 0;
            while (pivot < L && (usedRow[pivot] || !((matrix[pivot] >> column) & 1))) {
                pivot++;
            }
            if (pivot == L) {
                continue;
            }
            usedRow[pivot] = true;
            for (size_t row = 0; row < L; row++) {
                if (row != pivot && ((matrix[row] >> column) & 1)) {
                    matrix[row] ^= matrix[pivot];
                    rhs[row] = rhs[row] != rhs[pivot];
                }
            }
        }
        uint64_t solution = 0;
        for (size_t row = 0; row < L; row++) {
            if (matrix[row] == 0) {
                if (rhs[row]) {
                    return {};
                }
                continue;
            }
            solution |= uint64_t(rhs[row]) << std::countr_zero(matrix[row]);
        }
        return solution;
    }
};

} // namespace kconsensus
