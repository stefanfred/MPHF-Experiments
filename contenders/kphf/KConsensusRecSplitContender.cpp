#include "KConsensusRecSplitContender.hpp"

template <size_t k>
void runKConsensusRecSplit(size_t N) {
    KConsensusRecSplitContender<256, 0.1, k, false>(N).run();
    KConsensusRecSplitContender<256, 0.1, k, true>(N).run();
    KConsensusRecSplitContender<2048, 0.03, k, false>(N).run();
    KConsensusRecSplitContender<2048, 0.03, k, true>(N).run();
    KConsensusRecSplitContender<32768, 0.01, k, false>(N).run();
    KConsensusRecSplitContender<32768, 0.01, k, true>(N).run();
    KConsensusRecSplitContender<32768, 0.003, k, false>(N).run();
    KConsensusRecSplitContender<32768, 0.003, k, true>(N).run();
}

bool kConsensusRecSplitSupports(size_t k) {
    return k == 2 || k == 4 || k == 8 || k == 16;
}

void kConsensusRecSplitContenderRunner(size_t N, size_t k) {
    switch (k) {
        case 2:  runKConsensusRecSplit<2>(N); break;
        case 4:  runKConsensusRecSplit<4>(N); break;
        case 8:  runKConsensusRecSplit<8>(N); break;
        case 16: runKConsensusRecSplit<16>(N); break;
        default: break;
    }
}
