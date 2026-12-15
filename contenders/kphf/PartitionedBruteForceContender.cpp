#include "PartitionedBruteForceContender.hpp"

#include <iostream>
#include "DispatchK.h"

/**
 * Larger superbins save space (fewer outer bits per key) but need exponentially more seeds per superbin:
 * the construction evaluates about n * 2^seedBits hash functions, so configurations above maxSeedBits are skipped.
 */
static constexpr double maxSeedBits = 16;

template <size_t k, size_t superbinFactor>
void runPartitionedBruteForce(size_t N, double loadFactor) {
    using C = PartitionedBruteForceContender<k, superbinFactor>;
    if (C::K > N) {
        return;
    }
    double bits = C::seedBits(N, loadFactor);
    if (!(bits <= maxSeedBits)) {
        std::cout << "Skipping PartitionedBruteForce K=" << C::K << " (k=" << k << ", loadFactor=" << loadFactor
                  << "): needs " << bits << " seed bits per superbin" << std::endl;
        return;
    }
    // Measured (k = 128): superbins needing ~13.5 seed bits exceed 10 us per key at load factor 1 and, for small
    // extraBits, at load factor 0.9; smaller superbins (<= 4.4 bits) are fast for all extraBits.
    if (bits > 8 && loadFactor > 0.95) {
        return;
    }
    for (double extraBits : {0.1, 0.5, 2.0}) {
        if (bits > 8 && loadFactor > 0.85 && extraBits < 2.0) {
            continue;
        }
        C(N, loadFactor, extraBits, 1.2).run();
    }
}

template <size_t k>
struct PartitionedBruteForceContenderRunner {
    void operator() (size_t N, double loadFactor) const {
        runPartitionedBruteForce<k, 2>(N, loadFactor);
        runPartitionedBruteForce<k, 4>(N, loadFactor);
        if constexpr (k <= 16) {
            runPartitionedBruteForce<k, 8>(N, loadFactor);
        }
        if constexpr (k <= 4) {
            runPartitionedBruteForce<k, 16>(N, loadFactor);
        }
    }
};

void partitionedBruteForceContenderRunner(size_t N, size_t k, double loadFactor) {
    dispatchK<PartitionedBruteForceContenderRunner>(k, N, loadFactor);
}
