#include "FingerprintGroupBumpingContender.hpp"

void fingerprintGroupBumpingContenderRunner(size_t N, size_t k, double loadFactor) {
    using namespace kphf::FingerprintGroupBumping;
    // f = 0: group size chosen per layer from the actual loads. Smaller fixed f = smaller groups: more keys end in
    // layer 0, so queries get faster (about 2x at f=0.2 for light loads) at the cost of space
    for (double f : {0.0, 0.5, 0.3, 0.2, 0.1}) {
        FingerprintGroupBumpingContender<MidRank16>(N, k, loadFactor, f).run();
    }
    FingerprintGroupBumpingContender<SuxRank9>(N, k, loadFactor, 0.0).run();
    FingerprintGroupBumpingContender<BiRank16>(N, k, loadFactor, 0.0).run();
}
