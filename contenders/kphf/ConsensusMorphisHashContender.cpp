#include "ConsensusMorphisHashContender.hpp"

/**
 * Configurations selected with consensusMorphisHashGridRunner (all below 10 us per key of construction time).
 * Leaf seeds are integrated into the tree (same space and speed as a separate array), retrieval solutions are stored
 * separately (aligned 64-bit reads make queries about 20% faster, same space).
 */
void consensusMorphisHashContenderRunner(size_t N) {
    ConsensusMorphisHashContender<32, 3, 6, 0.03, 0.1, true, false>(N).run();
    ConsensusMorphisHashContender<40, 3, 5, 0.03, 0.1, true, false>(N).run();
    ConsensusMorphisHashContender<40, 3, 5, 0.01, 0.1, true, false>(N).run();
    ConsensusMorphisHashContender<40, 4, 5, 0.03, 0.1, true, false>(N).run();
    ConsensusMorphisHashContender<40, 4, 5, 0.01, 0.1, true, false>(N).run();
}

void consensusMorphisHashFlatContenderRunner(size_t N) {
    ConsensusMorphisHashFlatContender<40, 3, 5, 2.0, 0.1, true>(N).run();
}

void consensusMorphisHashGridRunner(size_t N) {
    // Leaf size L and seed pair width reduction ws (tree: overhead 0.03, leafOverhead 0.1, integrated, solTogether)
    ConsensusMorphisHashContender<32, 3, 6, 0.03, 0.1, true, true>(N).run();
    ConsensusMorphisHashContender<32, 4, 6, 0.03, 0.1, true, true>(N).run();
    ConsensusMorphisHashContender<32, 5, 6, 0.03, 0.1, true, true>(N).run();
    ConsensusMorphisHashContender<24, 4, 6, 0.03, 0.1, true, true>(N).run();
    ConsensusMorphisHashContender<24, 5, 6, 0.03, 0.1, true, true>(N).run();
    ConsensusMorphisHashContender<28, 5, 6, 0.03, 0.1, true, true>(N).run();
    ConsensusMorphisHashContender<36, 4, 5, 0.03, 0.1, true, true>(N).run();
    ConsensusMorphisHashContender<40, 3, 5, 0.03, 0.1, true, true>(N).run();
    ConsensusMorphisHashContender<40, 4, 5, 0.03, 0.1, true, true>(N).run();
    ConsensusMorphisHashContender<40, 3, 5, 0.01, 0.1, true, true>(N).run();
    ConsensusMorphisHashContender<40, 4, 5, 0.01, 0.1, true, true>(N).run();
    // Tree overhead, leaf overhead and height
    ConsensusMorphisHashContender<32, 4, 6, 0.1, 0.1, true, true>(N).run();
    ConsensusMorphisHashContender<32, 3, 6, 0.01, 0.1, true, true>(N).run();
    ConsensusMorphisHashContender<32, 4, 6, 0.01, 0.1, true, true>(N).run();
    ConsensusMorphisHashContender<32, 4, 6, 0.03, 0.0, true, true>(N).run();
    ConsensusMorphisHashContender<32, 4, 6, 0.03, 0.3, true, true>(N).run();
    ConsensusMorphisHashContender<32, 4, 4, 0.03, 0.1, true, true>(N).run();
    ConsensusMorphisHashContender<32, 4, 8, 0.03, 0.1, true, true>(N).run();
    // Layouts: leaf seeds integrated into the tree or separate, retrieval solutions together with the seeds or separate
    ConsensusMorphisHashContender<32, 4, 6, 0.03, 0.1, true, false>(N).run();
    ConsensusMorphisHashContender<32, 4, 6, 0.03, 0.1, false, true>(N).run();
    ConsensusMorphisHashContender<32, 4, 6, 0.03, 0.1, false, false>(N).run();
    ConsensusMorphisHashContender<32, 3, 6, 0.03, 0.1, false, false>(N).run();
    // Flat (threshold-based bumping with consensus, threshold size 5 and overload 2.0 are best for K = 32 at 1e6 keys)
    ConsensusMorphisHashFlatContender<24, 4, 5, 2.0, 0.1, true>(N).run();
    ConsensusMorphisHashFlatContender<32, 3, 5, 2.0, 0.1, true>(N).run();
    ConsensusMorphisHashFlatContender<32, 4, 5, 2.0, 0.1, true>(N).run();
    ConsensusMorphisHashFlatContender<32, 5, 5, 2.0, 0.1, true>(N).run();
    ConsensusMorphisHashFlatContender<40, 3, 5, 2.0, 0.1, true>(N).run();
    ConsensusMorphisHashFlatContender<40, 4, 5, 2.0, 0.1, true>(N).run();
    ConsensusMorphisHashFlatContender<32, 4, 5, 2.0, 0.3, true>(N).run();
    ConsensusMorphisHashFlatContender<32, 4, 5, 2.0, 0.1, false>(N).run();
}
