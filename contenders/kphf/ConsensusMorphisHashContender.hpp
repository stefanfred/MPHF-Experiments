#pragma once

#include <memory>
#include <ConsensusMorphisHashFlat.hpp>
#include "Contender.h"

/**
 * MorphisHash leaves in k-Consensus-RecSplit, with consensus-encoded seed pairs, see kconsensus::ConsensusMorphisHash.
 */
template <size_t L, size_t ws, size_t height, double overhead, double leafOverhead, bool integrated, bool solTogether>
class ConsensusMorphisHashContender : public Contender {
    public:
        using phf_t = kconsensus::ConsensusMorphisHash<L, ws, height, overhead, leafOverhead, integrated, solTogether>;
        std::unique_ptr<phf_t> phf;

        explicit ConsensusMorphisHashContender(size_t N) : Contender(N, 1.0) {
        }

        std::string name() override {
            return std::string("ConsensusMorphisHash")
                + " l=" + std::to_string(L)
                + " ws=" + std::to_string(ws)
                + " height=" + std::to_string(height)
                + " bucketSize=" + std::to_string(phf_t::bucketSize)
                + " overhead=" + std::to_string(overhead)
                + " leafOverhead=" + std::to_string(leafOverhead)
                + " integrated=" + std::to_string(integrated)
                + " solTogether=" + std::to_string(solTogether);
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

/** Flat variant: threshold-based bumping with consensus maps to buckets of L keys, see kconsensus::ConsensusMorphisHashFlat */
template <size_t L, size_t ws, int thresholdSize, double overload, double leafOverhead, bool solTogether>
class ConsensusMorphisHashFlatContender : public Contender {
    public:
        using phf_t = kconsensus::ConsensusMorphisHashFlat<L, ws, thresholdSize, overload, leafOverhead, solTogether>;
        std::unique_ptr<phf_t> phf;

        explicit ConsensusMorphisHashFlatContender(size_t N) : Contender(N, 1.0) {
        }

        std::string name() override {
            return std::string("ConsensusMorphisHashFlat")
                + " l=" + std::to_string(L)
                + " ws=" + std::to_string(ws)
                + " thresholdSize=" + std::to_string(thresholdSize)
                + " overload=" + std::to_string(overload)
                + " leafOverhead=" + std::to_string(leafOverhead)
                + " solTogether=" + std::to_string(solTogether);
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

void consensusMorphisHashContenderRunner(size_t N);
void consensusMorphisHashFlatContenderRunner(size_t N);
/** Grid over layouts and parameters, only used to select the configurations of the runners above */
void consensusMorphisHashGridRunner(size_t N);
