#include "ThresholdBasedBumpingOldContender.hpp"

#include "DispatchK.h"

template <size_t k>
struct ThresholdBasedBumpingOldContenderRunner {
    void operator() (size_t N) const {
        if constexpr (k >= 2) { // The bumped k-perfect hash function of the original implementation needs k >= 2
            ThresholdBasedBumpingOldContender<k>(N).run();
        }
    }
};

void thresholdBasedBumpingOldContenderRunner(size_t N, size_t k) {
    dispatchK<ThresholdBasedBumpingOldContenderRunner>(k, N);
}
