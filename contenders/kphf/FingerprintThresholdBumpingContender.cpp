#include "FingerprintThresholdBumpingContender.hpp"

void fingerprintThresholdBumpingContenderRunner(size_t N, size_t k, double loadFactor) {
    // Best (bits, gamma) at 2M keys: 1 bit for k <= 5 below minimal, 2-3 bits for k = 5..16 minimal,
    // 2-4 bits for k = 100; more bits give fewer layers and faster queries.
    FingerprintThresholdBumpingContender<1>(N, k, loadFactor, 1.2).run();
    FingerprintThresholdBumpingContender<2>(N, k, loadFactor, 1.35).run();
    FingerprintThresholdBumpingContender<3>(N, k, loadFactor, 1.2).run();
    FingerprintThresholdBumpingContender<4>(N, k, loadFactor, 1.1).run();
    FingerprintThresholdBumpingContender<5>(N, k, loadFactor, 1.1).run();
}
