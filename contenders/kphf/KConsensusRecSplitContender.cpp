#include "KConsensusRecSplitContender.hpp"

template <size_t height, double overhead, size_t k>
void runKConsensusRecSplitPair(size_t N) {
    if constexpr (k > 1 || height >= 2) {
        KConsensusRecSplitContender<height, overhead, k, false>(N).run();
        KConsensusRecSplitContender<height, overhead, k, true>(N).run();
    }
}

/**
 * (height, overhead) pairs selected with the grid search of kConsensusRecSplitGridRunner at N = 1e7 (bits per key in
 * parentheses): the Pareto front of space and construction time, from fast to compact. The most compact pairs are
 * close to 10 us per key of construction time and are cut off by the watchdog on slower machines.
 */
template <size_t k>
void runKConsensusRecSplit(size_t N) {
    if constexpr (k == 1) {
        runKConsensusRecSplitPair<10, 0.1, k>(N);   // 1.575
        runKConsensusRecSplitPair<7, 0.03, k>(N);   // 1.498
        runKConsensusRecSplitPair<10, 0.03, k>(N);  // 1.485
        runKConsensusRecSplitPair<8, 0.01, k>(N);   // 1.467
        runKConsensusRecSplitPair<10, 0.01, k>(N);  // 1.460
        runKConsensusRecSplitPair<12, 0.01, k>(N);  // 1.458
        runKConsensusRecSplitPair<9, 0.003, k>(N);  // not measured locally (above 11 us per key)
    } else if constexpr (k <= 16) {
        runKConsensusRecSplitPair<3, 0.1, k>(N);    // k = 16: 0.2619
        runKConsensusRecSplitPair<5, 0.03, k>(N);   // 0.2280
        runKConsensusRecSplitPair<4, 0.01, k>(N);   // 0.2250
        runKConsensusRecSplitPair<7, 0.01, k>(N);   // 0.2161
        runKConsensusRecSplitPair<6, 0.003, k>(N);  // 0.2138
        runKConsensusRecSplitPair<9, 0.003, k>(N);  // 0.2117
    } else {
        runKConsensusRecSplitPair<0, 0.1, k>(N);    // k = 256: 0.0333
        runKConsensusRecSplitPair<3, 0.03, k>(N);   // 0.0277
        runKConsensusRecSplitPair<4, 0.01, k>(N);   // 0.0243
        runKConsensusRecSplitPair<4, 0.003, k>(N);  // 0.0230
        runKConsensusRecSplitPair<6, 0.003, k>(N);  // 0.0226
        runKConsensusRecSplitPair<6, 0.001, k>(N);  // 0.0221
        runKConsensusRecSplitPair<8, 0.001, k>(N);  // 0.0220
    }
}

template <size_t height, size_t k>
void runKConsensusRecSplitGridRow(size_t N) {
    if constexpr (k > 1 || height >= 2) {
        KConsensusRecSplitContender<height, 0.3, k, false>(N).run();
        KConsensusRecSplitContender<height, 0.1, k, false>(N).run();
        KConsensusRecSplitContender<height, 0.03, k, false>(N).run();
        KConsensusRecSplitContender<height, 0.01, k, false>(N).run();
        KConsensusRecSplitContender<height, 0.003, k, false>(N).run();
        KConsensusRecSplitContender<height, 0.001, k, false>(N).run();
    }
}

template <size_t k, size_t minHeight, size_t... heights>
void runKConsensusRecSplitGridRows(size_t N, std::index_sequence<heights...>) {
    (runKConsensusRecSplitGridRow<minHeight + heights, k>(N), ...);
}

/** Dense (height, overhead) grid, only used to select the configurations of runKConsensusRecSplit */
template <size_t k>
void runKConsensusRecSplitGrid(size_t N) {
    // Heights for bucket sizes from max(k, 64) to 2^17
    constexpr size_t logk = consensus::intLog2(k);
    constexpr size_t minHeight = logk >= 6 ? 0 : 6 - logk;
    runKConsensusRecSplitGridRows<k, minHeight>(N, std::make_index_sequence<18 - logk - minHeight>());
}

bool kConsensusRecSplitSupports(size_t k) {
    return k == 1 || k == 2 || k == 4 || k == 8 || k == 16 || k == 128 || k == 256;
}

void kConsensusRecSplitContenderRunner(size_t N, size_t k) {
    switch (k) {
        case 1:   runKConsensusRecSplit<1>(N); break;
        case 2:   runKConsensusRecSplit<2>(N); break;
        case 4:   runKConsensusRecSplit<4>(N); break;
        case 8:   runKConsensusRecSplit<8>(N); break;
        case 16:  runKConsensusRecSplit<16>(N); break;
        case 128: runKConsensusRecSplit<128>(N); break;
        case 256: runKConsensusRecSplit<256>(N); break;
        default: break;
    }
}

bool kConsensusRecSplitGridSupports(size_t k) {
    return k == 1 || k == 16 || k == 256;
}

void kConsensusRecSplitGridRunner(size_t N, size_t k) {
    switch (k) {
        case 1:   runKConsensusRecSplitGrid<1>(N); break;
        case 16:  runKConsensusRecSplitGrid<16>(N); break;
        case 256: runKConsensusRecSplitGrid<256>(N); break;
        default: break;
    }
}
