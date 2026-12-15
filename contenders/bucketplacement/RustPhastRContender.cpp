#include "RustPhastRContender.h"

// Configurations of the PHastR paper: 8-bit seeds with slices of 2^10 (trade-off sweep and ablation of the
// number of layouts), 10-bit seeds with slices of 2^11 stored with unaligned reads.
void rustPHastRContenderRunner(size_t N) {
    using S = RustPhastRContender::Storage;
    for (uint32_t lambda100 = 400; lambda100 <= 500; lambda100 += 25)
        RustPhastRContender(N, 8, 10, lambda100, 2, S::U8).run();
    for (uint32_t layouts = 0; layouts < 2; layouts++)
        RustPhastRContender(N, 8, 10, layouts == 0 ? 500 : 475, layouts, S::U8).run();
    for (uint32_t lambda100 = 550; lambda100 <= 650; lambda100 += 25)
        RustPhastRContender(N, 10, 11, lambda100, 2, S::BitFieldVecUnaligned).run();
}
