#pragma once

#include <PartitionedBruteForce.hpp>
#include "Contender.h"

/**
 * Partitioned brute-force search: superbins of K = k * superbinFactor keys (minimal K-perfect outer function),
 * each mapped to its K/(alpha k) bins by a seed that is stored with Consensus.
 */
template <size_t k, size_t superbinFactor>
class PartitionedBruteForceContender : public Contender {
    public:
        static constexpr size_t K = k * superbinFactor;
        using kphf_t = kphf::PartitionedBruteForce::PartitionedBruteForce<k, K>;
        kphf_t kphf;
        double extraBits;
        double overload;

        PartitionedBruteForceContender(size_t N, double loadFactor, double extraBits, double overload)
                : Contender(N, k, loadFactor), extraBits(extraBits), overload(overload) {
        }

        /** Seed bits a superbin needs for the given setting, without constructing anything */
        static double seedBits(size_t N, double loadFactor) {
            size_t M = (N + k - 1) / k * (1.0 / loadFactor); // same as Contender::M
            return kphf::PartitionedBruteForce::seedBits(K, kphf::PartitionedBruteForce::binsPerFullSuperbin(K, N, M), k);
        }

        std::string name() override {
            return std::string("PartitionedBruteForce")
                    + " K=" + std::to_string(K)
                    + " extraBits=" + std::to_string(extraBits)
                    + " overload=" + std::to_string(overload)
                    + " seedBitsPerSuperbin=" + std::to_string(kphf.seedBitsPerSuperbin());
        }

        void construct(const std::vector<std::string> &keys) override {
            kphf = kphf_t(keys, M, extraBits, overload);
        }

        size_t sizeBits() override {
            return kphf.count_bits();
        }

        void performQueries(const std::span<std::string> keys) override {
            auto x = [&] (std::string &key) {
                return kphf(key);
            };
            doPerformQueries(keys, x);
        }

        void performTest(const std::span<std::string> keys) override {
            auto x = [&] (std::string &key) {
                return kphf(key);
            };
            doPerformTest(keys, x);
        }

        size_t lookup(std::string &key) override {
            return kphf(key);
        }

        bool hasLookup() const override { return true; }
};

void partitionedBruteForceContenderRunner(size_t N, size_t k, double loadFactor = 1.0);
