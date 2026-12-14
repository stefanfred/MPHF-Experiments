#pragma once

#include <iostream> // needed by consensus/UnalignedBitVector.h
#include <memory>
#include <ConsensusRecSplit.h>
#include <ConsensusRecSplitQueryOptimized.h>
#include "Contender.h"

/**
 * Consensus-RecSplit generalized to minimal k-perfect hashing (branch k-perfect-consensus of ConsensusRecSplit):
 * the splitting tree stops at tasks of k keys. bucketSize is the size of the RecSplit base case of the bucketing
 * k-perfect hash function (power of 2), k must be a power of 2 as well.
 */
template <size_t bucketSize, double overhead, size_t k, bool queryOptimized>
class KConsensusRecSplitContender : public Contender {
    public:
        using phf_t = std::conditional_t<queryOptimized,
                consensus::ConsensusRecSplitQueryOptimized<bucketSize, overhead, k>,
                consensus::ConsensusRecSplit<bucketSize, overhead, k>>;
        std::unique_ptr<phf_t> phf;

        explicit KConsensusRecSplitContender(size_t N) : Contender(N, k, 1.0) {
        }

        std::string name() override {
            return std::string("KConsensusRecSplit")
                + " bucketSize=" + std::to_string(bucketSize)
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

/** k must be one of 2, 4, 8, 16 (powers of 2 among the compiled values of k) */
bool kConsensusRecSplitSupports(size_t k);
void kConsensusRecSplitContenderRunner(size_t N, size_t k);
