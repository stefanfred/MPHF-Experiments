#include "ThresholdBasedBumpingConsensusContender.hpp"

#include <tlx/math/integer_log2.hpp>
#include <DispatchK.h>

template <size_t k, size_t threshold_size>
void dispatchOverloadsConsensus(size_t N) {
    {ThresholdBasedBumpingConsensusContender<k, threshold_size>(N, 1.05).run();}
    {ThresholdBasedBumpingConsensusContender<k, threshold_size>(N, 1.10).run();}
    {ThresholdBasedBumpingConsensusContender<k, threshold_size>(N, 1.20).run();}
    {ThresholdBasedBumpingConsensusContender<k, threshold_size>(N, 1.30).run();}
    {ThresholdBasedBumpingConsensusContender<k, threshold_size>(N, 1.40).run();}
    {ThresholdBasedBumpingConsensusContender<k, threshold_size>(N, 1.50).run();}
    {ThresholdBasedBumpingConsensusContender<k, threshold_size>(N, 1.60).run();}
    {ThresholdBasedBumpingConsensusContender<k, threshold_size>(N, 1.80).run();}
    {ThresholdBasedBumpingConsensusContender<k, threshold_size>(N, 2.00).run();}
    {ThresholdBasedBumpingConsensusContender<k, threshold_size>(N, 2.20).run();}
}

/**
 * Slower but more space-efficient configurations. Larger overloads help mostly for small k (k=1: 4.2 -> 3.2 bits/key
 * from overload 2.5 to 6), a tune closer to 1 (less slack in the consensus search) saves only about 1% of space for
 * up to 4x the construction time (measured at N=1e6, k=1,16,256).
 */
template <size_t k, size_t threshold_size>
void dispatchSlowConsensus(size_t N) {
    for (double overload : {2.5, 3.0, 4.0, 6.0, 8.0, 12.0}) {
        ThresholdBasedBumpingConsensusContender<k, threshold_size>(N, overload).run();
    }
    for (double tune : {1.01, 1.002}) {
        ThresholdBasedBumpingConsensusContender<k, threshold_size>(N, 2.5, tune).run();
    }
}

template <size_t k>
struct ThresholdBasedBumpingConsensusContenderRunner {
    void operator() (size_t N) const {
        constexpr size_t firstSize = tlx::integer_log2_ceil(k) >= 6 ? tlx::integer_log2_ceil(k) - 4 : 2;
        dispatchOverloadsConsensus<k, firstSize>(N);
        dispatchOverloadsConsensus<k, firstSize + 1>(N);
        dispatchOverloadsConsensus<k, firstSize + 2>(N);
        dispatchOverloadsConsensus<k, firstSize + 3>(N);
        dispatchOverloadsConsensus<k, firstSize + 4>(N);
        dispatchOverloadsConsensus<k, firstSize + 5>(N);
        dispatchOverloadsConsensus<k, firstSize + 6>(N);
        dispatchOverloadsConsensus<k, firstSize + 7>(N);
        dispatchSlowConsensus<k, firstSize>(N);
        dispatchSlowConsensus<k, firstSize + 1>(N);
        dispatchSlowConsensus<k, firstSize + 2>(N);
        dispatchSlowConsensus<k, firstSize + 3>(N);
        dispatchSlowConsensus<k, firstSize + 4>(N);
    }
};

void thresholdBasedBumpingConsensusContenderRunner(size_t N, size_t k) {
    dispatchK<ThresholdBasedBumpingConsensusContenderRunner>(k, N);
}
