#include "LayeredThresholdBumpingContender.hpp"

void layeredThresholdBumpingContenderRunner(size_t N, size_t k, double loadFactor) {
    // (gamma, c, w): the most space-efficient settings found for k in {1, 5, 16, 100} near alpha = 1
    for (auto [gamma, c, w] : std::vector<std::tuple<double, double, double>>{
             {1.2, 0.5, 2}, {1.2, 1.0, 1}, {1.1, 1.0, 2}, {1.5, 1.0, 2}, {1.0, 0.5, 2}}) {
        LayeredThresholdBumpingContender(N, k, loadFactor, gamma, c, w).run();
    }
}
