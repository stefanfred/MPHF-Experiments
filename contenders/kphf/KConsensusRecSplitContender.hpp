#pragma once

#include <memory>
#include <KConsensusRecSplit.hpp>
#include "Contender.h"

/**
 * Consensus-RecSplit generalized to minimal k-perfect hashing (branch k-perfect-consensus of ConsensusRecSplit):
 * splitting trees of the given height stop at tasks of k keys, so buckets have k * 2^height keys (k a power of 2).
 * See kconsensus::KConsensusRecSplit for the handling of the keys that do not fill a whole bucket.
 */
template <size_t height, double overhead, size_t k, bool queryOptimized>
class KConsensusRecSplitContender : public Contender {
    public:
        using phf_t = kconsensus::KConsensusRecSplit<height, overhead, k, queryOptimized>;
        std::unique_ptr<phf_t> phf;

        explicit KConsensusRecSplitContender(size_t N) : Contender(N, k, 1.0) {
        }

        std::string name() override {
            return std::string("KConsensusRecSplit")
                + " height=" + std::to_string(height)
                + " bucketSize=" + std::to_string(phf_t::bucketSize)
                + " overhead=" + std::to_string(overhead)
                + " queryOptimized=" + std::to_string(queryOptimized);
        }

        void construct(const std::vector<std::string> &keys) override {
            phf = std::make_unique<phf_t>(std::span(keys.begin(), keys.end()));
        }

        size_t sizeBits() override {
            return phf->getBits();
        }

        void performQueries(const std::span<std::string> keys) override {
            doPerformQueries(keys, *phf);
        }

        void performTest(const std::span<std::string> keys) override {
            doPerformTest(keys, *phf);
        }

        size_t lookup(std::string &key) override {
            return (*phf)(key);
        }

        bool hasLookup() const override { return true; }
};

/** k must be a power of 2 among the compiled values of k */
bool kConsensusRecSplitSupports(size_t k);
void kConsensusRecSplitContenderRunner(size_t N, size_t k);
/** Dense (height, overhead) grid for k = 1, 16, 256 that is used to select the configurations of the runner above */
bool kConsensusRecSplitGridSupports(size_t k);
void kConsensusRecSplitGridRunner(size_t N, size_t k);
