#pragma once

#include <FingerprintThresholdBumping.hpp>
#include "Contender.h"

template <int BITS>
class FingerprintThresholdBumpingContender : public Contender {
    public:
        kphf::FingerprintThresholdBumping::FingerprintThresholdBumping<BITS> kphf;
        double gamma;

        /**
         * @tparam BITS bits per threshold code (2^BITS - 1 thresholds plus "keep all")
         * @param gamma overloading of each layer (>= 1)
         */
        FingerprintThresholdBumpingContender(size_t N, size_t k, double loadFactor, double gamma)
                : Contender(N, k, loadFactor), gamma(gamma) {
        }

        std::string name() override {
            return std::string("FingerprintThresholdBumping")
                    + " bits=" + std::to_string(BITS)
                    + " gamma=" + std::to_string(gamma);
        }

        void construct(const std::vector<std::string> &keys) override {
            kphf = kphf::FingerprintThresholdBumping::FingerprintThresholdBumping<BITS>(keys, k_contender, M, gamma);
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

void fingerprintThresholdBumpingContenderRunner(size_t N, size_t k, double loadFactor);
