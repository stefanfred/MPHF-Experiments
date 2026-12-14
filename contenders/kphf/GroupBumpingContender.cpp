#include "GroupBumpingContender.hpp"

void groupBumpingContenderRunner(size_t N, size_t k, double loadFactor) {
    using namespace kphf::GroupBumping;
    // f = 0: group size chosen per layer from the actual loads; the fixed values trade space for query time
    for (double f : {0.0, 0.3, 0.5, 0.632, 0.75}) {
        GroupBumpingContender<BiRank16>(N, k, loadFactor, f).run();
    }
    GroupBumpingContender<SuxRank9>(N, k, loadFactor, 0.0).run();
}
